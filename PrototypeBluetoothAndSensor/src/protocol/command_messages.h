#ifndef COMMAND_MESSAGES_HEADER
#define COMMAND_MESSAGES_HEADER

#ifdef __cplusplus
extern "C" {
#endif

#include "commands.h"
#include "stdint.h"

/**
 * @brief In-memory model of the protocol messages (see docs/BluetoothLinkProtocol.md).
 * This header carries the data structures only: no function, no behavior.
 * The parser (command_parser) produces request messages, the encoder (command_encoder)
 * serializes response/error/event messages, the dispatcher (command_dispatcher) routes
 * between them.
 *
 * Ownership rule: the string fields are non-owning views (into the parsed line buffer or
 * the response scratch buffer), valid until that buffer is reused or split again.
 */

/**
 * @brief Message header, used in all requests (hence excluding the event/notification messages)
 * This message header gives context to both the client and the embedded device about the current operation.
 */
typedef struct
{
    message_type_t type;       // message type
    const char* command_name; // non owning model: pointer to command name
    uint32_t request_id;      // id of the request (used for correlation ids)
} message_header_t;

/**
 * @brief describes a Command message (including header and input arguments)
 * @note `arguments` is a non-owning view into the parsed line buffer: valid until the next
 * parse, and mutable (the parser may split it in place on the separators).
 */
typedef struct
{
    message_header_t header;     // Message header
    uint32_t args_length;       // Length of arguments buffer
    char* arguments;            // argument buffer (encoded args with separators)
} command_message_t;

/**
 * @brief response message structure (OK frames, device → client).
 * @note `payload` is a non-owning view into the response/output buffer: valid until that
 * buffer is reused, and mutable (the caller may split it in place when re-encoding).
 */
typedef struct
{
    message_header_t header;     // Message header
    uint32_t payload_length;    // command payload buffer length
    char* payload;              // command payload buffer (encoded with separators)
} response_message_t;

/**
 * @brief error message structure (ERR frames, device → client).
 */
typedef struct
{
    message_header_t header;     // message header
    command_error_t error_code;  // decoded error code (encoded as a text token on the wire)
} error_message_t;

/**
 * @brief event message structure (EVT frames, device → client, spontaneous).
 * Events carry no request id: they are not correlated to any request.
 * @note `payload` is a non-owning view, same rule as response_message_t.
 */
typedef struct
{
    message_type_t type;         // message type (MESSAGE_TYPE_EVENT)
    const char* event_name;     // non owning model: pointer to the event name
    char* payload;              // event payload buffer (encoded with separators)
    uint32_t payload_length;    // payload buffer length
} event_message_t;

#ifdef __cplusplus
}
#endif

#endif // COMMAND_MESSAGES_HEADER
