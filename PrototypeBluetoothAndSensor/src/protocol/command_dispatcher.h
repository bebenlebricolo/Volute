#ifndef COMMAND_DISPATCHER_HEADER
#define COMMAND_DISPATCHER_HEADER

#ifdef __cplusplus
extern "C" {
#endif

#include "command_messages.h"
#include "stdbool.h"
#include "stdint.h"

/**
 * @brief Payload scratch size handed to the handlers.
 * Device → client frames are capped at 240 bytes (one GATT notification); reserving room
 * for the "OK|<NAME>|<SEQ>|" header (a long name plus a 10-digit SEQ) leaves ~192 bytes
 * of payload. The dispatcher's output buffer should be at least
 * COMMAND_DISPATCHER_PAYLOAD_SIZE + 64 bytes.
 */
#define COMMAND_DISPATCHER_PAYLOAD_SIZE (192U)
#define COMMAND_DISPATCHER_RESPONSE_PAYLOAD_SIZE (COMMAND_DISPATCHER_PAYLOAD_SIZE + 64U)

/**
 * @brief Command handler contract.
 * Handlers are application-layer components: each of them is pre-wired to the application
 * modules it needs (typed accessors such as config_get(), ring buffer API, ...) and never
 * receives dependencies through the dispatcher. They are serialization-agnostic: they
 * decode the argument tokens themselves (the arguments view is mutable, split in place
 * is allowed) and write the response payload (text, grammar of the command's OK frame)
 * into the provided scratch buffer.
 *
 * @param[in] request parsed request message (views into the parsed line buffer)
 * @param[out] payload response payload scratch buffer
 * @param[in] payload_capacity scratch buffer capacity
 * @param[out] payload_length how many bytes the handler wrote in the payload buffer
 * @return ERR_OK on success (the payload is embedded in the OK frame), any other
 *  command_error_t otherwise (the dispatcher encodes the ERR frame).
 */
typedef command_error_t (*command_handler_fn_t)(const command_message_t* request,
                                             char* payload,
                                             uint16_t payload_capacity,
                                             uint16_t* payload_length);

/**
 * @brief Handles one parsed request and encodes the response line, transport-ready.
 *
 * Routing rules:
 *  - unknown wire name           → ERR|<NAME>|<SEQ>|UNKNOWN_CMD (the frame is valid, the
 *    command is not)
 *  - known command, no handler   → ERR|<NAME>|<SEQ>|NOT_IMPLEMENTED (the static handler
 *    table, command_handler_table in handlers/command_handlers.{h,cpp}, is the
 *    execution-side source of truth)
 *  - handler error              → ERR|<NAME>|<SEQ>|<CODE> (the handler's own code)
 *  - handler success            → OK|<NAME>|<SEQ>|<PAYLOAD>
 *  - NEXT frame                 → ERR|NEXT|<SEQ>|BAD_STATE while no paginated session
 *    subsystem exists
 *
 * @param[in,out] request parsed request message (the handler may tokenize arguments in place)
 * @param[out] out_line response line buffer (transport-ready line, trailing '\n' included)
 * @param[in] out_capacity response line buffer capacity
 * @return the encoded line length (including '\n'), or 0 when nothing could be encoded
 *  (internal failure: unencodable payload, response buffer too small). The caller then
 *  drops the request: the parser guarantees that malformed frames never reach this
 *  function, so a real request never goes unanswered without an encoded ERR frame.
 */
uint32_t command_dispatcher_dispatch(command_message_t* request,
                                     char* out_line,
                                     uint32_t out_capacity);

#ifdef __cplusplus
}
#endif

#endif // COMMAND_DISPATCHER_HEADER
