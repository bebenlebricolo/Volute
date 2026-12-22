#ifndef LINE_READER_HEADER
#define LINE_READER_HEADER

#ifdef __cplusplus
extern "C" {
#endif

#include <stdbool.h>
#include <stdint.h>

/**
 * @file line_reader.h
 * @brief First stage of the protocol layer (see README.md, "Line reader contract", and
 * docs/BluetoothLinkProtocol.md, "Line discipline"): reassembles '\n'-terminated lines from
 * a raw RX byte stream (Bluetooth SPP, USB CDC, GATT — one reader per transport).
 *
 * Instances live in a static pool inside line_reader.c (AvrAsyncCore i2c-style handle
 * pattern): the caller only holds a line_reader_handle_t obtained from line_reader_register_handle().
 * The internal state (ring buffer, resync flags) never leaves the .c file.
 */

/**
 * @brief Maximum content length of one client → device line (protocol frame limit).
 * The internal line buffer holds LINE_READER_MAX_LINE_LENGTH + 1 bytes (NUL terminator).
 */
#define LINE_READER_MAX_LINE_LENGTH (128U)

/**
 * @brief LINE_READER_MAX_INSTANCES is overridable and controls how many independent line readers can be implemented in RAM.
 * Each line reader instance is meant to be use with a single transport layer (USB CDC, Bluetooth SPP classic, Bluetooth LE GATT endpoint)
 */
#ifndef LINE_READER_MAX_INSTANCES
#define LINE_READER_MAX_INSTANCES (3U)
#endif

/**
 * @brief Handle value output by line_reader_register_handle() when the pool is full.
 */
#define LINE_READER_INVALID_HANDLE (0xFFU)

/**
 * @brief Encodes the various states this line reader can be in.
 */
typedef enum
{
    LINE_READER_ERROR_OK,             // Buffer was accepted and we reached an end of line, internal line buffer is ready.
    LINE_READER_ERROR_READ_OK_NO_EOL, // Buffer was accepted but we haven't reached the end of the line yet (probably a chunked message)
    LINE_READER_ERROR_TOO_LONG, // Either incoming buffer is too long or the current line is too big (when reassembled from multiple messages): the
                                // line is discarded and the reader resynchronizes on the next '\n' (never truncated)
    LINE_READER_ERROR_INVALID,  // Invalid line structure: byte >= 0x80 (reserved binary-frame magic), embedded '\0', or an isolated '\r'; the line is
                                // discarded and the stream resynchronizes on the next '\n'
    LINE_READER_ERROR_NULL_POINTER,       // One or more pointer parameters are NULL
    LINE_READER_ERROR_INSTANCE_NOT_FOUND, // Given handle is out of range or was not registered (see line_reader_register_handle)
    LINE_READER_ERROR_UNKNOWN,            // Unknown internal issue
} line_reader_error_t;

/**
 * @brief Type safe variant to design a line reader handle
 */
typedef uint8_t line_reader_handle_t;

/**
 * @brief Registers a new line reader instance and outputs its handle.
 * @param[out] handle : registered handle (0 .. LINE_READER_MAX_INSTANCES - 1) on success,
 *  LINE_READER_INVALID_HANDLE when the pool is full
 * @return true on success, false when the pool is full or handle is NULL
 */
bool line_reader_register_handle(line_reader_handle_t* handle);

/**
 * @brief Releases a previously registered instance (frees its slot and resets its state).
 * Out-of-range ids are ignored.
 * @param[in] handle : handle returned by line_reader_register_handle()
 */
void line_reader_release_handle(const line_reader_handle_t handle);

/**
 * @brief Reads bytes from RX data and accumulates them into the instance's internal ring buffer
 * until a complete command is reassembled.
 *
 * The reader owns all the reassembly memory (ring buffer inside the .c, same two-cursor +
 * capacity scheme as tools/debug_line_reader.c): the caller just feeds each received chunk
 * exactly once — no consumed counter, no poll, no chunk bookkeeping on the client side.
 *
 * Input data is screened to find the '\n' character (signals the end of the command).
 * '\r\n' line termination is tolerated ('\r' right before the '\n' is swallowed, even when it
 * arrived in a previous chunk). An isolated '\r' character is considered invalid (on purpose,
 * this character is forbidden in the protocol layer).
 *
 * One command at a time (HTTP-like): a call reports at most one completed command, and any
 * bytes chained after its terminating '\n' are dropped, not buffered. The completed command
 * is held in the ring until line_reader_get_full_line() siphons it (and resets the reader).
 * A command may span several chunks: partial data stays in the ring between calls.
 *
 * The delivered line is NUL-terminated (line[line_length] == '\0'), as expected by
 * command_parser_parse_message(). Empty lines are reported as LINE_READER_ERROR_OK with
 * line_length == 0; the parser rejects them, so the caller simply discards them.
 *
 * @param[in]  handle        : reader instance handle (from line_reader_register_handle)
 * @param[in]  buffer        : received chunk (can be partial / contain several commands)
 * @param[in]  buffer_length : received chunk length
 * @return line_reader_error_t:
 *  - LINE_READER_ERROR_OK            : a line termination character was found (internal line buffer is ready to be read)
 *  - LINE_READER_ERROR_READ_OK_NO_EOL: chunk was accepted but no line termination character was found yet (keep feeding chunks)
 *  - LINE_READER_ERROR_TOO_LONG      : the reassembled command would exceed LINE_READER_MAX_LINE_LENGTH: it is discarded and the reader keeps
 * discarding until the next '\n' (resync), the line is never truncated.
 *  - LINE_READER_ERROR_INVALID       : invalid character (byte >= 0x80, embedded '\0', isolated '\r'); same discard + resync as TOO_LONG
 *  - LINE_READER_ERROR_NULL_POINTER  : buffer is NULL
 *  - LINE_READER_ERROR_INSTANCE_NOT_FOUND : bad handle
 */
line_reader_error_t line_reader_read_buffer(const line_reader_handle_t handle, const char* const buffer, uint32_t buffer_length);

/**
 * @brief Siphons the complete line out of the internal ring buffer and resets the reader.
 *
 * This is where the clean happens: the command is copied from the internal ring into the
 * instance's line buffer and the ring is fully reset (drain automatique — one command at a
 * time, chained commands are invalid by construction). No separate clear call is needed.
 *
 * @note only meaningful after a LINE_READER_ERROR_OK return from line_reader_read_buffer().
 *  The returned pointer stays valid until the next line_reader_get_full_line() call that
 *  siphons a new command (or until line_reader_release_handle()).
 * @param[in]  handle      : reader instance handle
 * @param[out] line        : internal line buffer (read-write) -> this buffer will usually be modified in place by the command_parser.
 * @param[out] line_length : internal line length (<= LINE_READER_MAX_LINE_LENGTH); the line is NUL-terminated at line[*line_length]
 * @return LINE_READER_ERROR_OK, LINE_READER_ERROR_UNKNOWN if no complete line is pending,
 *  or INSTANCE_NOT_FOUND / NULL_POINTER on bad arguments
 */
line_reader_error_t line_reader_get_full_line(const line_reader_handle_t handle, char** line, uint32_t* const line_length);

#ifdef __cplusplus
}
#endif

#endif // LINE_READER_HEADER
