#include "command_parser.h"

#include "command_resolver.h"

#include "string.h"

/**
 * @brief Maximum number of top-level fields a frame can carry.
 * CMD frames carry at most four (TYPE|NAME|SEQ|ARGS); the payload grammar forbids '|',
 * so a fifth field means a malformed frame.
 */
#define FRAME_MAX_FIELD_COUNT (4U)

/**
 * @brief Parses a decimal token into a 32-bit unsigned integer.
 * Digits only (no sign, no whitespace) and overflow checked: a SEQ token that does not
 * fit in 32 bits is a malformed frame, not a wrapped-around correlation id.
 * @param[in] token NUL-terminated decimal token
 * @param[out] out_value parsed value (only meaningful when the function returns true)
 * @return true when the whole token is a valid decimal number
 */
static bool parse_u32(const char* token, uint32_t * const out_value)
{
    if((token == NULL) || (token[0] == '\0'))
    {
        return false;
    }

    uint32_t value = 0;
    for(uint32_t i = 0U; token[i] != '\0'; i++)
    {
        if((token[i] < '0') || (token[i] > '9'))
        {
            return false;
        }

        uint32_t digit = (uint32_t)(token[i] - '0');
        if(value > ((UINT32_MAX - digit) / 10U))
        {
            return false; // overflow: the SEQ token does not fit in 32 bits
        }
        value = (value * 10U) + digit;
    }

    *out_value = value;
    return true;
}

bool command_parser_parse_message(char* buffer, uint32_t buffer_length, command_message_t* const out_message)
{
    if((buffer == NULL) || (out_message == NULL) || (buffer_length == 0U))
    {
        return false;
    }

    // The line discipline hands over NUL-terminated lines (without the trailing '\n').
    if(buffer[buffer_length] != '\0')
    {
        return false;
    }

    // Split the frame in place: every top-level '|' becomes a '\0', turning each field
    // into a valid C string viewed by the output message.
    // Note: this is a non-owning implementation: each array item will point to the start byte of each field.
    char* fields[FRAME_MAX_FIELD_COUNT] = {0};
    fields[0] = buffer;
    uint32_t field_count = 1U;

    // Scans all characters, look for classic separators and illegal characters
    for(uint32_t i = 0U; i < buffer_length; i++)
    {
        const char current = buffer[i];

        // Line discipline leftovers: not part of a clean frame.
        if(('\n' == current) || ('\r' == current))
        {
            return false;
        }

        // Found frame splitter
        if('|' == current)
        {
            buffer[i] = '\0';
            if(field_count < FRAME_MAX_FIELD_COUNT)
            {
                fields[field_count] = &buffer[i + 1U];
            }
            field_count++;
        }
    }

    // A fifth field means a '|' inside a payload: forbidden by the grammar.
    if(field_count > FRAME_MAX_FIELD_COUNT)
    {
        return false;
    }

    // Now proceed with message decoding
    const message_type_t type = command_resolver_decode_message_type(fields[0]);

    // The device only receives requests: OK/ERR/EVT frames are device → client only.
    switch(type)
    {
        case MESSAGE_TYPE_COMMAND:
        {
            // CMD|<NAME>|<SEQ>|<ARGS> — the ARGS separator may be omitted (empty args).
            if((field_count != 3U) && (field_count != 4U))
            {
                return false;
            }

            // An empty command name is not a name.
            if('\0' == fields[1][0])
            {
                return false;
            }

            uint32_t request_id = 0U;
            if(false == parse_u32(fields[2], &request_id))
            {
                return false;
            }

            out_message->header.type = type;
            out_message->header.command_name = fields[1];
            out_message->header.request_id = request_id;

            // Three fields only: the arguments view points at the final terminator (empty args).
            out_message->arguments = (4U == field_count) ? fields[3]
                                                        : (fields[2] + strlen(fields[2]) + 1U);
            out_message->args_length = (uint32_t)strlen(out_message->arguments);
            return true;
        }

        case MESSAGE_TYPE_NEXT:
        {
            // NEXT|<SEQ> — no command name, no arguments: the frame continues whatever
            // paginated session is currently open.
            if(field_count != 2U)
            {
                return false;
            }

            uint32_t request_id = 0U;
            if(false == parse_u32(fields[1], &request_id))
            {
                return false;
            }

            out_message->header.type = type;
            out_message->header.command_name = NULL;
            out_message->header.request_id = request_id;
            out_message->arguments = NULL;
            out_message->args_length = 0U;
            return true;
        }

        default:
            // Unknown type, or a device → client frame (OK/ERR/EVT): not a valid request.
            return false;
    }
}
