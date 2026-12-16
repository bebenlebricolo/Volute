#ifndef COMMAND_ENCODER_HEADER
#define COMMAND_ENCODER_HEADER

#ifdef __cplusplus
extern "C" {
#endif

#include "command_messages.h"
#include "stdbool.h"
#include "stdint.h"

/**
 * @brief Serializes an OK response message into a transport-ready line.
 *
 * @param[in] response response message (header.type must be MESSAGE_TYPE_OK)
 * @param[out] out_line output buffer: receives "OK|<NAME>|<SEQ>|<PAYLOAD>\n"
 * @param[in] out_capacity total capacity of the output buffer
 * @param[out] out_length encoded line length, including the trailing '\n'
 * @return true when the frame has been encoded, false on invalid input (type mismatch,
 *  error code without a wire name, forbidden character in a field) or when the output
 *  buffer is too small (the buffer contents are then undefined).
 */
bool command_encoder_write_response(const response_message_t* const response,
                                    char* const out_line,
                                    const uint32_t out_capacity,
                                    uint32_t * const out_length);

/**
 * @brief Serializes an error message into a transport-ready line.
 *
 * @param[in] error error message (header.type must be MESSAGE_TYPE_ERROR)
 * @param[out] out_line output buffer: receives "ERR|<NAME>|<SEQ>|<CODE>\n"
 * @param[in] out_capacity total capacity of the output buffer
 * @param[out] out_length encoded line length, including the trailing '\n'
 * @return true when the frame has been encoded, false on invalid input (type mismatch,
 *  error code without a wire name, forbidden character in a field) or when the output
 *  buffer is too small (the buffer contents are then undefined).
 * @note the wire name of the error is looked up in the resolver: ERR_OK and the sentinel
 *  (no wire name) are refused — an ERR frame always carries an actual error.
 */
bool command_encoder_write_error(const error_message_t* const error,
                                 char* const out_line,
                                 const uint32_t out_capacity,
                                 uint32_t * const out_length);

/**
 * @brief Serializes an event message into a transport-ready line.
 *
 * @param[in] event event message (type must be MESSAGE_TYPE_EVENT)
 * @param[out] out_line output buffer: receives "EVT|<NAME>|<PAYLOAD>\n"
 * @param[in] out_capacity total capacity of the output buffer
 * @param[out] out_length encoded line length, including the trailing '\n'
 * @return true when the frame has been encoded, false on invalid input or when the output
 *  buffer is too small (the buffer contents are then undefined).
 */
bool command_encoder_write_event(const event_message_t* const event,
                                 char* const out_line,
                                 const uint32_t out_capacity,
                                 uint32_t * const out_length);

#ifdef __cplusplus
}
#endif

#endif // COMMAND_ENCODER_HEADER
