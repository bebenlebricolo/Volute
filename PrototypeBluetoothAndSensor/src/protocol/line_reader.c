// Line reader: reassembles '\n'-terminated commands from a raw RX byte stream.
// One instance per transport; instances live in a static pool (handles are plain indices,
// AvrAsyncCore i2c-style). Pure C, no dynamic allocation, cooperative main-loop context only.
//
// Reassembly model (same ring-buffer logic as tools/debug_line_reader.c): the reader owns all
// the memory. Bytes accumulate in a per-instance ring buffer (two cursors + capacity, capacity
// tells full from empty) until the terminating '\n'; then exactly one command is extracted into
// line[] (LINE_READER_ERROR_OK + line_reader_get_full_line()) and the whole ring is dropped —
// one command at a time, HTTP-like: anything chained after the first '\n' is discarded, not
// buffered. If no boundary is found before the ring is full (LINE_READER_MAX_LINE_LENGTH),
// the command is discarded and the reader resynchronizes on the next '\n'.
// No consumed counter, no poll: the caller just feeds each received chunk exactly once.

#include "line_reader.h"

#include <stdbool.h>
#include <stddef.h>

typedef struct
{
    // Ring buffer accumulating the in-progress command.
    char buffer[LINE_READER_MAX_LINE_LENGTH];
    uint8_t capacity;                            // number of valid bytes in the ring (full when == MAX)
    uint8_t write_cursor;                        // next cell to write
    uint8_t read_cursor;                         // first unread cell
    bool pending_cr;                             // a '\r' was seen but not yet followed by '\n' (CRLF swallow)
    bool discarding;                             // resync mode after TOO_LONG/INVALID: drop everything until the next '\n'
    bool line_ready;                             // a complete command is held in the ring, waiting for line_reader_get_full_line()
    bool used;                                   // slot registered via line_reader_register_handle()
    char line[LINE_READER_MAX_LINE_LENGTH + 1U]; // +1: NUL terminator expected by the parser
    uint32_t line_length;                        // current fill of `line`
} line_reader_state_t;

// Reader instances, each one is isolated in memory
static line_reader_state_t instances[LINE_READER_MAX_INSTANCES];

static bool instance_valid(const line_reader_handle_t handle)
{
    return (handle < LINE_READER_MAX_INSTANCES) && instances[handle].used;
}

static void reset_ring(line_reader_state_t* const reader)
{
    reader->capacity = 0U;
    reader->write_cursor = 0U;
    reader->read_cursor = 0U;
    reader->pending_cr = false;
}

static void reset_state(line_reader_state_t* const reader)
{
    reset_ring(reader);
    reader->discarding = false;
    reader->line_ready = false;
    reader->line_length = 0U;
    reader->line[0] = '\0';
}

bool line_reader_register_handle(line_reader_handle_t* handle)
{
    if(NULL == handle)
    {
        return false;
    }

    for(uint8_t i = 0U; i < LINE_READER_MAX_INSTANCES; i++)
    {
        if(false == instances[i].used)
        {
            instances[i].used = true;
            reset_state(&instances[i]);
            *handle = i;
            return true;
        }
    }

    *handle = LINE_READER_INVALID_HANDLE;
    return false;
}

void line_reader_release_handle(const line_reader_handle_t handle)
{
    if(handle < LINE_READER_MAX_INSTANCES)
    {
        instances[handle].used = false;
        reset_state(&instances[handle]);
    }
}

/**
 * @brief Writes a single character at the ring's write cursor.
 * @param[in] current : character to be written
 * @return true  : ring is full, the in-progress command is overlong (nothing was written)
 * @return false : character was accepted
 */
static bool write_at_cursor(line_reader_state_t* const reader, const char current)
{
    if(reader->capacity >= LINE_READER_MAX_LINE_LENGTH)
    {
        return true;
    }

    reader->buffer[reader->write_cursor] = current;
    reader->write_cursor++;
    reader->write_cursor %= LINE_READER_MAX_LINE_LENGTH;
    reader->capacity++;
    return false;
}

/**
 * @brief Siphons the ring content into line[] (NUL-terminated) and forces a full reset of the
 * ring: one command at a time, the rest of the buffer is drained (bytes chained after the
 * terminating '\n' were already dropped when the command completed).
 */
static void siphon_line(line_reader_state_t* const reader)
{
    uint8_t index = reader->read_cursor;
    uint32_t len = 0U;

    while(len < reader->capacity)
    {
        reader->line[len] = reader->buffer[index];
        index = (index + 1U) % LINE_READER_MAX_LINE_LENGTH;
        len++;
    }

    reader->line[len] = '\0';
    reader->line_length = len;
    reset_ring(reader);
    reader->line_ready = false;
}

line_reader_error_t line_reader_read_buffer(const line_reader_handle_t handle, const char* const buffer, uint32_t buffer_length)
{
    if(false == instance_valid(handle))
    {
        return LINE_READER_ERROR_INSTANCE_NOT_FOUND;
    }

    if(NULL == buffer)
    {
        return LINE_READER_ERROR_NULL_POINTER;
    }

    line_reader_state_t* const reader = &instances[handle];
    line_reader_error_t result = LINE_READER_ERROR_READ_OK_NO_EOL;

    // A command was ready but never siphoned by the client: drop it (one command at a time).
    if(reader->line_ready)
    {
        reset_ring(reader);
        reader->line_ready = false;
    }

    // Consume data byte by byte
    for(uint32_t i = 0U; i < buffer_length; i++)
    {
        const char current = buffer[i];

        // Dropping mode -> everything goes down the sink!
        if(reader->discarding)
        {
            // Resync mode: drop everything until the next '\n' (inclusive).
            if('\n' == current)
            {
                reader->discarding = false;
            }
            continue;
        }

        if('\n' == current)
        {
            // Complete command: hold it in the ring for line_reader_get_full_line() and drop
            // the rest of the chunk (one command at a time, HTTP-like). A pending '\r' right
            // before the '\n' is swallowed (CRLF terminals).
            reader->line_ready = true;
            return LINE_READER_ERROR_OK;
        }

        // Reserved binary-frame magic or embedded NUL: invalid line.
        if(((uint8_t)current >= 0x80U) || ('\0' == current))
        {
            reset_ring(reader);
            reader->discarding = true;
            result = LINE_READER_ERROR_INVALID;
            continue;
        }

        if('\r' == current)
        {
            // Tentatively accept: valid only if the next byte is the terminating '\n'.
            if(reader->pending_cr)
            {
                // Two '\r' in a row: the first one was isolated.
                reset_ring(reader);
                reader->discarding = true;
                result = LINE_READER_ERROR_INVALID;
                continue;
            }
            reader->pending_cr = true;
            continue;
        }

        // Any other byte after a '\r' means that '\r' was isolated: forbidden in the protocol layer.
        if(reader->pending_cr)
        {
            reset_ring(reader);
            reader->discarding = true;
            result = LINE_READER_ERROR_INVALID;
            continue;
        }

        // Frame cap: an overlong command is discarded, never truncated.
        if(write_at_cursor(reader, current))
        {
            reset_ring(reader);
            reader->discarding = true;
            result = LINE_READER_ERROR_TOO_LONG;
            continue;
        }
    }

    return result;
}

line_reader_error_t line_reader_get_full_line(const line_reader_handle_t handle, char** line, uint32_t* const line_length)
{
    if(false == instance_valid(handle))
    {
        return LINE_READER_ERROR_INSTANCE_NOT_FOUND;
    }

    if((NULL == line) || (NULL == line_length))
    {
        return LINE_READER_ERROR_NULL_POINTER;
    }

    line_reader_state_t* const reader = &instances[handle];
    if(false == reader->line_ready)
    {
        // No complete command pending (get_full_line called without a LINE_READER_ERROR_OK).
        return LINE_READER_ERROR_UNKNOWN;
    }

    // Siphon the command out of the ring and force a full reset of the buffer (drain automatique).
    siphon_line(reader);

    *line = reader->line;
    *line_length = reader->line_length;
    return LINE_READER_ERROR_OK;
}
