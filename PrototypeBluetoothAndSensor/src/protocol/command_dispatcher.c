#include "command_dispatcher.h"

#include "command_encoder.h"
#include "command_resolver.h"
#include "handlers/command_handlers.h"

#include "stddef.h"

// The static handler mapping (command_handler_table) is application-layer knowledge:
// it lives in handlers/command_handlers.{h,cpp}. The dispatcher only references it
// here and knows nothing about the handlers' dependencies.

// Response payload scratch: handlers write here, the dispatcher embeds the view in the OK
// frame. Static by design: no dynamic allocation, single cooperative execution context.
static char payload_scratch[COMMAND_DISPATCHER_PAYLOAD_SIZE];

/**
 * @brief Encodes an ERR frame for a request and returns the encoded line length.
 * @param[in] command_name command (or frame) name echoed in the ERR frame
 * @param[in] request_id request SEQ echoed in the ERR frame
 * @param[in] error error code to encode
 * @param[out] out_line response line buffer
 * @param[in] out_capacity response line buffer capacity
 * @return the encoded line length (including '\n'), 0 on encoding failure
 */
static uint32_t write_error_frame(const char* command_name,
                                  const uint32_t request_id,
                                  const command_error_t error,
                                  char* const out_line,
                                  const uint32_t out_capacity)
{
    error_message_t message = {0};
    message.header.type = MESSAGE_TYPE_ERROR;
    message.header.command_name = command_name;
    message.header.request_id = request_id;
    message.error_code = error;

    uint32_t line_length = 0U;
    if(false == command_encoder_write_error(&message, out_line, out_capacity, &line_length))
    {
        return 0U;
    }

    return line_length;
}

uint32_t command_dispatcher_dispatch(command_message_t* request,
                                     char* out_line,
                                     uint32_t out_capacity)
{
    if((request == NULL) || (out_line == NULL) || (out_capacity == 0U))
    {
        return 0U;
    }

    switch(request->header.type)
    {
        case MESSAGE_TYPE_COMMAND:
        {
            const command_t command = command_resolver_decode_command(request->header.command_name);

            // Unknown wire name: the frame is valid, the command is not.
            if(CMD_UNKNOWN == command)
            {
                return write_error_frame(request->header.command_name,
                                         request->header.request_id,
                                         ERR_UNKNOWN_CMD,
                                         out_line,
                                         out_capacity);
            }

            // Known command, no handler yet: firmware work in progress.
            if(command_handler_table[command] == NULL)
            {
                return write_error_frame(request->header.command_name,
                                         request->header.request_id,
                                         ERR_NOT_IMPLEMENTED,
                                         out_line,
                                         out_capacity);
            }

            uint16_t payload_length = 0U;
            const command_error_t error = command_handler_table[command](request,
                                                           payload_scratch,
                                                           (uint16_t)sizeof(payload_scratch),
                                                           &payload_length);

            if(ERR_OK != error)
            {
                return write_error_frame(request->header.command_name,
                                         request->header.request_id,
                                         error,
                                         out_line,
                                         out_capacity);
            }

            // Success: embed the payload view in the OK frame.
            response_message_t response = {0};
            response.header.type = MESSAGE_TYPE_OK;
            response.header.command_name = request->header.command_name;
            response.header.request_id = request->header.request_id;
            response.payload = payload_scratch;
            response.payload_length = payload_length;

            uint32_t line_length = 0U;
            if(false == command_encoder_write_response(&response, out_line, out_capacity, &line_length))
            {
                return 0U;
            }

            return line_length;
        }

        case MESSAGE_TYPE_NEXT:
        {
            // No paginated session subsystem yet: a NEXT frame with no open session is
            // answered with the frame's own kind as name (see the protocol doc).
            const char* next_name = NULL;
            if(false == command_resolver_get_message_type_name(MESSAGE_TYPE_NEXT, &next_name))
            {
                return 0U;
            }

            return write_error_frame(next_name,
                                    request->header.request_id,
                                    ERR_BAD_STATE,
                                    out_line,
                                    out_capacity);
        }

        default:
            // The parser only outputs CMD/NEXT requests: anything else is a caller bug.
            return 0U;
    }
}
