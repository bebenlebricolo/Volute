#ifndef DEBUG_LINE_READER
#define DEBUG_LINE_READER

#ifdef __cplusplus
extern "C" {
#endif

#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>

/**
 * @file this debug line reader is used to parse incoming (partial) RX buffers (either USB, Bluetooth SPP classic, or BLE GATT)
 * and recomposes the whole message, chunk by chunk, until reaching one or more full printable messages.
 */

/**
 * @brief maximum internal buffer capacity
 */
#define DEBUG_LINE_READER_MAX_BUFFER_LENGTH (128U)

typedef size_t (*print_func_t)(const char* buffer);                  // Used to map to Serial.print()
typedef size_t (*println_func_t)(const char* buffer);                // Used to map to Serial.println()
typedef size_t (*write_func_t)(const char* buffer, size_t length); // Used to map to Serial.write()

/**
 * @brief Used to configure the debug reader to use any print/println functions
 *
 */
typedef struct
{
    print_func_t print;     // Commonly Serial.print
    println_func_t println; // Commonly Serial.println
    write_func_t write;     // Commonly Serial.write
} debug_reader_config_t;

/**
 * @brief Shorter enum than the typical line_reader(.h)
 * Used to check line reading mechanism.
 */
typedef enum
{
    DEBUG_READER_ERROR_OK,                // Buffer was accepted and we reached at least one end of message
    DEBUG_READER_ERROR_ARG,               // Invalid arguments.
    DEBUG_READER_ERROR_READ_OK_NO_EOL,    // Buffer was accepted but we haven't reached the end of the end of a message yet.

    /**
     * @brief Buffer was accepted, but the incoming data stream is too
     * long to fit in the internal line buffer.
     * As a consequence, the partial internal line buffer has been flushed using the provided printing functions.
     */
    DEBUG_READER_ERROR_READ_OK_FLUSHED,
    DEBUG_READER_ERROR_UNKNOWN,           // Unknown internal issue
} debug_reader_error_t;

/**
 * @brief Used to configure the debug line reader
 * @param config configuration of the printxx functions
 */
void debug_line_reader_init(const debug_reader_config_t * config);

/**
 * @brief Read/accumulate bytes in the internal line buffer and flush complete messages if input data
 * either completes a pending message (in memory) or contains several complete messages (like "A\0B\0C\0" -> 3 complete messages in a short buffer).
 *
 * It will also flush partial messages when the internal buffer's capacity is reached (to make room for the next messages).
 * In such conditions, the pending data is flushed "as-is" with no special treatment, so that a very long incoming message can
 * be printed out piece by piece without further handling.
 *
 * This function looks for '\0' and 'ETX' (EndOfText = 0x03) patterns and considers them as message terminators.
 * Note that '\r' carriage return characters are silently swallowed, and '\n' are preserved (to ensure proper message display for multiline payloads).
 *
 * The reader owns the reassembly memory.
 * @param[in] buffer : received chunk (may be partial / contain several lines)
 * @param[in] length : chunk length (a single chunk must not exceed DEBUG_LINE_READER_MAX_BUFFER_LENGTH)
 * @return DEBUG_READER_ERROR_OK if at least one full message was completed and printed out
 *         DEBUG_READER_ERROR_READ_OK_NO_EOL if no End of Message characters were found (keep accumulating),
 *         DEBUG_READER_ERROR_READ_OK_FLUSHED if the internal buffer was offloaded (line too long),
 *         DEBUG_READER_ERROR_ARG on NULL buffer
 */
debug_reader_error_t debug_line_reader_read_buffer(char* buffer, uint16_t length);


/**
 * @brief Flushes all pending messages from the internal buffer (including incomplete ones) and clears
 * the internal memory.
 * When a partial message is written out, an optional trailing message can also be printed out to indicate the
 * truncating (see the warn parameter).
 *
 * @param[in] warn : when set, this function will produce a trailing message indicating that the last printed part comes from a partially received message.
 * @return total characters count that were read and flushed.
 */
uint8_t debug_line_reader_flush_all(bool warn);

#ifdef __cplusplus
}
#endif

#endif // DEBUG_LINE_READER
