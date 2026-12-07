#ifndef MESSAGE_PARSER_HEADER
#define MESSAGE_PARSER_HEADER

#ifdef __cplusplus
extern "C" {
#endif

#include "commands.h"
#include "stdint.h"

/**
 * @brief Message header, used in all requests (hence excluding the event/notification messages)
 * This message header gives context to both the client and the embedded device about the current operation.
 */
typedef struct
{
    MessageType_t type;       // message type
    const char* command_name; // non owning model: pointer to command name
    uint32_t request_id;      // id of the request (used for correlation ids)
} MessageHeader_t;

/**
 * @brief describes a Command message (including header and input arguments)
 * @note `arguments` is a non-owning view into the parsed line buffer: valid until the next
 * parse, and mutable (the parser may split it in place on the separators).
 */
typedef struct
{
    MessageHeader_t header;     // Message header
    uint32_t args_length;       // Length of arguments buffer
    char* arguments;            // argument buffer (encoded args with separators)
} CommandMessage_t;

/**
 * @brief response message binary structure.
 * @note `payload` is a non-owning view into the response/output buffer: valid until that
 * buffer is reused, and mutable (the caller may split it in place when re-encoding).
 */
typedef struct
{
    MessageHeader_t header;     // Message header
    uint32_t payload_length;    // command payload buffer length
    char* payload;              // command payload buffer (encoded with separators)
} ResponseMessage_t;

typedef struct
{
    MessageHeader_t header; // message header
    CommandError_t error_code; // decoded error code (encoded as a text token on the wire)
} ErrorMessage_t;

// bool parse_message(const char* buffer, uint32_t buffer_length, );






#ifdef __cplusplus
}
#endif

#endif // MESSAGE_PARSER_HEADER