// Application-layer command handlers: pre-wired to the application modules
// (see command_handlers.h). Pure C (the application modules such as the config module
// are C too): the handler table in command_handler_table.c references them directly.

#include "command_handlers.h"
#include "config.h"
#include <string.h>

const char* mode_lookup[MODE_UNKNOWN] =
{
    [MODE_AUTO_LOGGING] = "AUTO",
    [MODE_SERVER] = "SERVER"
};


// Identity of the protocol/firmware pair (see the CMD_GET_INFO entry of the protocol doc).
// String macros carry no parentheses: they must concatenate with adjacent literals.
#define VOLUTE_PROTOCOL_VERSION "1"
#define VOLUTE_FIRMWARE_VERSION "0.1.0"
#define VOLUTE_HARDWARE_NAME "PICO"

command_error_t cmd_get_info(const command_message_t* request, char* payload, uint16_t payload_capacity, uint16_t* payload_length)
{
    (void)request;

    static const char INFO_PAYLOAD[] = "PROT=" VOLUTE_PROTOCOL_VERSION ",FW=" VOLUTE_FIRMWARE_VERSION ",HW=" VOLUTE_HARDWARE_NAME;

    const uint16_t length = (uint16_t)(sizeof(INFO_PAYLOAD) - 1U);
    if(payload_capacity < length)
    {
        // Cannot happen: the payload is a compile-time constant, way below the dispatcher
        // scratch size. Defensive only.
        return CMD_ERR_BAD_ARGS;
    }

    memcpy(payload, INFO_PAYLOAD, length);
    *payload_length = length;
    return CMD_ERR_OK;
}

command_error_t cmd_set_mode(const command_message_t* request, char* payload, uint16_t payload_capacity, uint16_t* payload_length)
{
    // Pre-wired dependency: the config module owns the single firmware instance.
    config_t* config = config_get();

    // Args grammar: auto | server (see the protocol doc)
    const char* applied_token = NULL;
    if(0 == strcasecmp(request->arguments, mode_lookup[MODE_AUTO_LOGGING]))
    {
        config->working_mode = MODE_AUTO_LOGGING;
        applied_token = mode_lookup[config->working_mode];
    }
    else if(0 == strcasecmp(request->arguments, mode_lookup[MODE_SERVER]))
    {
        config->working_mode = MODE_SERVER;
        applied_token = mode_lookup[config->working_mode];
    }
    else
    {
        return CMD_ERR_BAD_ARGS;
    }

    // NOTE: CMD_SET_MODE must terminate any active paginated transfer session (protocol doc).
    // No session subsystem yet: nothing to kill so far.

    // OK payload: the applied mode token
    const uint16_t length = (uint16_t)strlen(applied_token);
    if(payload_capacity < length)
    {
        // Cannot happen: the token is a compile-time constant, way below the dispatcher
        // scratch size. Defensive only.
        return CMD_ERR_BAD_ARGS;
    }

    memcpy(payload, applied_token, length);
    *payload_length = length;
    return CMD_ERR_OK;
}
