#ifndef MESSAGE_PARSER_HEADER
#define MESSAGE_PARSER_HEADER

#ifdef __cplusplus
extern "C" {
#endif

#include "command_messages.h"
#include "stdbool.h"
#include "stdint.h"

/**
 * @brief Parses one received line (NUL-terminated, WITHOUT the trailing '\n') into a
 * request message, splitting the frame in place.
 *
 * @param[in,out] buffer line buffer: the parser replaces every top-level '|' with a '\0',
 *  so all output views (command name, arguments) are valid C strings. The buffer must stay
 *  unchanged until the parsed message has been handled.
 * @param[in] buffer_length length of the line content, excluding the NUL terminator
 *  (the terminator is expected at buffer[buffer_length]).
 * @param[out] out_message parsed request message (contents undefined when the function
 *  returns false).
 * @return true when the frame is structurally valid, false on malformed frames.
 * @note A structurally valid frame with an unknown command name still parses: the
 *  dispatcher is in charge of answering it with ERR|<NAME>|<SEQ>|UNKNOWN_CMD. A malformed
 *  frame cannot be answered (no reliable NAME/SEQ can be extracted) and is discarded by
 *  the caller: the stream resynchronizes on the next '\n'.
 * @note Only client → device frames are accepted (CMD, NEXT); OK/ERR/EVT frames are
 *  device → client and never parse.
 * @note The command name is NOT decoded to a command_t here: the parser owns the framing,
 *  the dispatcher owns the semantics (command_resolver_decode_command is its to call).
 */
bool command_parser_parse_message(char* buffer, uint32_t buffer_length, command_message_t* const out_message);

#ifdef __cplusplus
}
#endif

#endif // MESSAGE_PARSER_HEADER
