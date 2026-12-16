#include "command_encoder.h"

#include "command_resolver.h"

#include "inttypes.h"
#include "stdio.h"
#include "string.h"

/**
 * @brief Checks that a length-delimited field carries no character forbidden by the frame
 * grammar: '|' is the field separator, '\n'/'\r' the line delimiters (see the "No escaping"
 * section of the protocol doc).
 * @return true when the field is encodable as-is
 */
static bool field_is_clean(const char* field, const uint32_t length)
{
    if(field == NULL)
    {
        return (length == 0U);
    }

    for(uint32_t i = 0U; i < length; i++)
    {
        if(('|' == field[i]) || ('\n' == field[i]) || ('\r' == field[i]))
        {
            return false;
        }
    }

    return true;
}

/**
 * @brief Same check for a NUL-terminated field (command/event names).
 */
static bool cstring_is_clean(const char* field)
{
    if(field == NULL)
    {
        return false;
    }

    return field_is_clean(field, (uint32_t)strlen(field));
}

bool command_encoder_write_response(const response_message_t* const response,
                                    char* const out_line,
                                    const uint32_t out_capacity,
                                    uint32_t * const out_length)
{
    if((response == NULL) || (out_line == NULL) || (out_length == NULL) || (out_capacity == 0U))
    {
        return false;
    }

    // The encoder is type-driven: the verb written on the wire must match the message kind.
    if(response->header.type != MESSAGE_TYPE_OK)
    {
        return false;
    }

    const char* verb = NULL;
    if(false == command_resolver_get_message_type_name(response->header.type, &verb))
    {
        return false;
    }

    // A name or payload carrying a field/line separator would corrupt the frame.
    if((false == cstring_is_clean(response->header.command_name))
    || (false == field_is_clean(response->payload, response->payload_length)))
    {
        return false;
    }

    // The payload is a length-delimited view (may not be NUL-terminated): bound it with %.*s.
    const int written = snprintf(out_line, out_capacity, "%s|%s|%lu|%.*s\n",
                                 verb,
                                 response->header.command_name,
                                 response->header.request_id,
                                 (int)response->payload_length, // Maps with the %.*s -> the .* part restricts the number of characters copied from the %s string (next parameter)
                                 response->payload);

    if((written < 0) || ((uint32_t)written >= out_capacity))
    {
        return false; // encoding error or output buffer too small
    }

    *out_length = (uint32_t)written;
    return true;
}

bool command_encoder_write_error(const error_message_t* const error,
                                 char* const out_line,
                                 const uint32_t out_capacity,
                                 uint32_t * const out_length)
{
    if((error == NULL) || (out_line == NULL) || (out_length == NULL) || (out_capacity == 0U))
    {
        return false;
    }

    // The encoder is type-driven: the verb written on the wire must match the message kind.
    if(error->header.type != MESSAGE_TYPE_ERROR)
    {
        return false;
    }

    const char* verb = NULL;
    if(false == command_resolver_get_message_type_name(error->header.type, &verb))
    {
        return false;
    }

    // An ERR frame always carries an actual error: success markers have no wire name.
    const char* error_name = NULL;
    if(false == command_resolver_get_error_name(error->error_code, &error_name))
    {
        return false;
    }

    // An echoed name carrying a field/line separator would corrupt the frame.
    if(false == cstring_is_clean(error->header.command_name))
    {
        return false;
    }

    const int written = snprintf(out_line, out_capacity, "%s|%s|%lu|%s\n",
                                 verb,
                                 error->header.command_name,
                                 error->header.request_id,
                                 error_name);

    if((written < 0) || ((uint32_t)written >= out_capacity))
    {
        return false; // encoding error or output buffer too small
    }

    *out_length = (uint32_t)written;
    return true;
}

bool command_encoder_write_event(const event_message_t* const event,
                                 char* const out_line,
                                 const uint32_t out_capacity,
                                 uint32_t * const out_length)
{
    if((event == NULL) || (out_line == NULL) || (out_length == NULL) || (out_capacity == 0U))
    {
        return false;
    }

    // The encoder is type-driven: the verb written on the wire must match the message kind.
    if(event->type != MESSAGE_TYPE_EVENT)
    {
        return false;
    }

    const char* verb = NULL;
    if(false == command_resolver_get_message_type_name(event->type, &verb))
    {
        return false;
    }

    // A name or payload carrying a field/line separator would corrupt the frame.
    if((false == cstring_is_clean(event->event_name))
    || (false == field_is_clean(event->payload, event->payload_length)))
    {
        return false;
    }

    // Events carry no request id: they are not correlated to any request.
    const int written = snprintf(out_line, out_capacity, "%s|%s|%.*s\n",
                                 verb,
                                 event->event_name,
                                 (int)event->payload_length,
                                 event->payload);

    if((written < 0) || ((uint32_t)written >= out_capacity))
    {
        return false; // encoding error or output buffer too small
    }

    *out_length = (uint32_t)written;
    return true;
}
