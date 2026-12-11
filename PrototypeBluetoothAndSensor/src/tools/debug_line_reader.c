#include "debug_line_reader.h"

#include <string.h>
#include <stdbool.h>

#define EOL (0x00)
#define ETX (0x03)

static debug_reader_config_t config;

typedef struct
{
    /**
     * @brief internal recomposed lines buffer.
     * This buffer stores partial messages using a circular buffer approach (limits memory remap).
     * It's written to when data is received chunked and end of messages are encoded with '\0' internally.
     * When a new complete message is available, it is printed out via the custom handlers (write).
     */
    char buffer[DEBUG_LINE_READER_MAX_BUFFER_LENGTH];
    uint8_t capacity;
    uint8_t write_cursor; // Indicates the current read/write position of the internal buffer (after a write, write_cursor is moved by one, so its pointing to the next char in line to be edited.)
    uint8_t read_cursor;  // Used to record the last end position of the last read. This is used when flushing data out.
} internal_state_t;


static internal_state_t state =
{
    .buffer = {0},
    .capacity = 0,
    .write_cursor = 0,
    .read_cursor = 0
};

void debug_line_reader_init(const debug_reader_config_t* p_config)
{
    config.print = p_config->print;
    config.println = p_config->println;
    config.write = p_config->write;
}

static void reset_line_buffer(void)
{
    memset(state.buffer, 0, DEBUG_LINE_READER_MAX_BUFFER_LENGTH);
    state.write_cursor = 0;
    state.read_cursor = 0;
    state.capacity = 0;
}

/**
 * @brief Writes a single character in the internal line buffer.
 * Returns the signal that we it's time to flush (true in this case)
 *
 * @param[in] current : current character that'll be written
 * @return true  : buffer is full, we need to flush out some data !
 * @return false : character was accepted, buffer still has some remaining capacity
 */
static bool write_at_cursor(const char current)
{
    if(state.capacity < DEBUG_LINE_READER_MAX_BUFFER_LENGTH)
    {
        state.buffer[state.write_cursor] = current;
        state.write_cursor++;
        state.write_cursor %= DEBUG_LINE_READER_MAX_BUFFER_LENGTH;
        state.capacity++;
    }

    // Signal we need to empty the buffer
    // Or that we found an end of message that needs to be flushed out now !
    if(state.capacity >= DEBUG_LINE_READER_MAX_BUFFER_LENGTH
    || current == '\0')
    {
        return true;
    }

    // Still some capacity left and no pending message to flush
    return false;
}

/**
 * @brief Flushes a single message and zeroes the buffer where characters have been copied/flushed
 */
static uint8_t flush_until_end_of_message()
{
    // Unfortunately we need a temporary flat buffer to let the write/print methods do their job (they need a contiguous address space to work)
    char out_buf[DEBUG_LINE_READER_MAX_BUFFER_LENGTH] = {0};
    uint8_t printed_chars = 0;
    uint8_t index = state.read_cursor;

    bool end_of_message_found = false;
    while(printed_chars < DEBUG_LINE_READER_MAX_BUFFER_LENGTH
        && false == end_of_message_found
        && printed_chars < state.capacity)
    {
        char current = state.buffer[index];

        // Stop here : don't copy the  null terminating character
        if(current == '\0')
        {
            // Swap the null terminating character by a new line feed (end of message -> new full log)
            current = '\n';
            end_of_message_found = true;
        }

        out_buf[printed_chars] = current;
        state.buffer[index] = 0;

        // Here, the current index reach the write_cursor.
        // When this happens while we haven't found a null character, it means we've exhausted all the available data to be sent out.
        // => We need to stop now (note that this clause overlaps with the printed_chars < MAX size one)
        index = (index + 1) % DEBUG_LINE_READER_MAX_BUFFER_LENGTH;
        printed_chars++;
    }

    // Update the read cursor
    state.read_cursor = index;
    state.capacity = state.capacity - printed_chars;

    // Otherwise, this is a silent drop.
    if(config.write != NULL && printed_chars > 0)
    {
        config.write(out_buf, printed_chars);
    }

    return printed_chars;
}

uint8_t debug_line_reader_flush_all(bool warn)
{
    // Unfortunately we need a temporary flat buffer to let the write/print methods do their job (they need a contiguous address space to work)
    char out_buf[DEBUG_LINE_READER_MAX_BUFFER_LENGTH] = {0};
    uint8_t printed_chars = 0;
    uint8_t index = state.read_cursor;

    while(printed_chars < state.capacity
        && printed_chars < DEBUG_LINE_READER_MAX_BUFFER_LENGTH)
    {
        char current = state.buffer[index];

        // Stop here : don't copy the  null terminating character
        if(current == '\0')
        {
            // Swap the null terminating character by a new line feed (end of message -> new full log)
            current = '\n';
        }

        out_buf[printed_chars] = current;
        state.buffer[index] = 0;

        // Here, the current index can reach the write_cursor.
        // When this happens while we haven't found a null character, it means we've exhausted all the available data to be sent out.
        // => We need to stop now (note that this clause overlaps with the printed_chars < MAX size one)
        index = (index + 1) % DEBUG_LINE_READER_MAX_BUFFER_LENGTH;
        printed_chars++;
    }

    // Otherwise, this is a silent drop.
    if(config.write != NULL && printed_chars > 0)
    {
        // Dump all data.
        config.write(out_buf, printed_chars);

        // Indicate the end of the buffer with a partial message
        if(printed_chars > 0
            && out_buf[printed_chars - 1] != '\n'
            && true == warn)
        {
            char additional_msg[] = "[... Partial message]\n";
            config.write(additional_msg, sizeof(additional_msg) - 1U); // Discard trailing \0
        }
    }

    // Completely clear the buffer and resets all pointers/trackers.
    reset_line_buffer();

    return printed_chars;
}

debug_reader_error_t debug_line_reader_read_buffer(char* buffer, uint16_t length)
{
    if (NULL == buffer)
    {
        return DEBUG_READER_ERROR_ARG;
    }

    bool has_flushed = false;
    bool flushed_complete_message = false;
    uint16_t printed_chars = 0;

    // Write to internal buffer and decode on-the-fly
    // All incoming chars will either be treated or sunk
    for(uint16_t i = 0 ; i < length ; i++)
    {
        char current = buffer[i];

        // Skip carriage return (swallowing)
        if(current == '\r')
        {
            continue;
        }

        // End of line ; used to indicate the end of the message.
        if(current == EOL || current == ETX)
        {
            // Replace by end of line
            current = '\0';
            flushed_complete_message = true;
        }

        // Note: new line feed \n are supported; as we may want to support multiline text.
        bool needs_flushing = write_at_cursor(current);
        if(needs_flushing)
        {
            // Buffer is full, time to clear some data !
            // Note: if we flush here and that an end of message was found, it'll also flush the pending message.
            printed_chars += flush_until_end_of_message();
            has_flushed = true;
        }
    }

    // Flushed data out (because the buffer was full, not because we've found a message boundary)
    if(true == has_flushed && false == flushed_complete_message)
    {
        return DEBUG_READER_ERROR_READ_OK_FLUSHED;
    }

    // At least one complete message was written out
    if(flushed_complete_message && printed_chars > 0)
    {
        return DEBUG_READER_ERROR_OK;
    }

    // Received a partial message, no flushes
    return DEBUG_READER_ERROR_READ_OK_NO_EOL;
}
