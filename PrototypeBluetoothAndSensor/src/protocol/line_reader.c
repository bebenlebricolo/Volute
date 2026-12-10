// Line reader: reassembles '\n'-terminated lines from a raw RX byte stream.
// One instance per transport; instances live in a static pool (handles are plain indices,
// AvrAsyncCore i2c-style). Pure C, no dynamic allocation, cooperative main-loop context only.

#include "line_reader.h"

#include <stdbool.h>
#include <stddef.h>

typedef struct
{
    char     line[LINE_READER_MAX_LINE_LENGTH + 1U]; // +1: NUL terminator expected by the parser
    uint32_t line_length;  // current fill of `line`
    bool     pending_cr;   // a '\r' was seen but not yet followed by '\n' (CRLF swallow)
    bool     discarding;   // resync mode after TOO_LONG/INVALID: drop everything until the next '\n'
    bool     used;         // slot registered via line_reader_register_handle()
} line_reader_state_t;

// Reader instances, each one is isolated in memory
static line_reader_state_t instances[LINE_READER_MAX_INSTANCES];

static bool instance_valid(const line_reader_handle_t handle)
{
    return (handle < LINE_READER_MAX_INSTANCES) && instances[handle].used;
}

static void reset_state(line_reader_state_t * const reader)
{
    reader->line_length = 0U;
    reader->pending_cr = false;
    reader->discarding = false;
    reader->line[0] = '\0';
}

bool line_reader_register_handle(line_reader_handle_t * handle)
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

line_reader_error_t line_reader_read_buffer(const line_reader_handle_t handle, const char * const buffer, uint32_t buffer_length, uint32_t * const consumed)
{
    if(false == instance_valid(handle))
    {
        return LINE_READER_ERROR_INSTANCE_NOT_FOUND;
    }

    if((NULL == consumed) || ((NULL == buffer) && (buffer_length > 0U)))
    {
        return LINE_READER_ERROR_NULL_POINTER;
    }

    line_reader_state_t * const reader = &instances[handle];
    uint32_t i = 0U;

    // Consume data byte by byte
    while(i < buffer_length)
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
            i++;
            continue;
        }

        if('\n' == current)
        {
            // A pending '\r' right before the '\n' is swallowed (CRLF terminals).
            reader->pending_cr = false;
            reader->line[reader->line_length] = '\0';
            *consumed = i + 1U;
            return LINE_READER_ERROR_OK;
        }

        // Reserved binary-frame magic or embedded NUL: invalid line.
        if(((uint8_t)current >= 0x80U) || ('\0' == current))
        {
            reader->discarding = true;
            reader->line_length = 0U;
            reader->line[0] = '\0';
            reader->pending_cr = false;
            *consumed = i + 1U;
            return LINE_READER_ERROR_INVALID;
        }

        if('\r' == current)
        {
            // Tentatively accept: valid only if the next byte is the terminating '\n'.
            if(reader->pending_cr)
            {
                // Two '\r' in a row: the first one was isolated.
                reader->discarding = true;
                reader->line_length = 0U;
                reader->line[0] = '\0';
                reader->pending_cr = false;
                *consumed = i + 1U;
                return LINE_READER_ERROR_INVALID;
            }
            reader->pending_cr = true;
            i++;
            continue;
        }

        // Any other byte after a '\r' means that '\r' was isolated: forbidden in the protocol layer.
        if(reader->pending_cr)
        {
            reader->discarding = true;
            reader->line_length = 0U;
            reader->line[0] = '\0';
            reader->pending_cr = false;
            *consumed = i + 1U;
            return LINE_READER_ERROR_INVALID;
        }

        // Frame cap: an overlong line is discarded, never truncated.
        if(reader->line_length >= LINE_READER_MAX_LINE_LENGTH)
        {
            reader->discarding = true;
            reader->line_length = 0U;
            reader->line[0] = '\0';
            *consumed = i + 1U;
            return LINE_READER_ERROR_TOO_LONG;
        }

        reader->line[reader->line_length] = current;
        reader->line_length++;
        i++;
    }

    *consumed = i;
    return LINE_READER_ERROR_READ_OK_NO_EOL;
}

line_reader_error_t line_reader_get_full_line(const line_reader_handle_t handle, char ** line, uint32_t * const line_length)
{
    if(false == instance_valid(handle))
    {
        return LINE_READER_ERROR_INSTANCE_NOT_FOUND;
    }

    if((NULL == line) || (NULL == line_length))
    {
        return LINE_READER_ERROR_NULL_POINTER;
    }

    *line = instances[handle].line;
    *line_length = instances[handle].line_length;
    return LINE_READER_ERROR_OK;
}

line_reader_error_t line_reader_clear(const line_reader_handle_t handle)
{
    if(false == instance_valid(handle))
    {
        return LINE_READER_ERROR_INSTANCE_NOT_FOUND;
    }

    instances[handle].line_length = 0U;
    instances[handle].pending_cr = false;
    instances[handle].line[0] = '\0';
    return LINE_READER_ERROR_OK;
}
