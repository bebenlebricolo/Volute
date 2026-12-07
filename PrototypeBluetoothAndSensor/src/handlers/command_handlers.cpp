// Application-layer command handlers: pre-wired to the application modules
// (see command_handlers.h). Implemented in C++ (they consume application types such as
// Config, see config.h) while keeping a C linkage so that the handler table in
// command_dispatcher.c stays pure C.

#include "command_handlers.h"

#include "config.h"

#include <string.h>

// Identity of the protocol/firmware pair (see the GET_INFO entry of the protocol doc).
// String macros carry no parentheses: they must concatenate with adjacent literals.
#define VOLUTE_PROTOCOL_VERSION "1"
#define VOLUTE_FIRMWARE_VERSION "0.1.0"
#define VOLUTE_HARDWARE_NAME "PICO"

CommandError_t cmd_get_info(const CommandMessage_t* request,
                            char* payload,
                            uint16_t payload_capacity,
                            uint16_t* payload_length)
{
    (void)request;

    static const char INFO_PAYLOAD[] = "PROT=" VOLUTE_PROTOCOL_VERSION ",FW=" VOLUTE_FIRMWARE_VERSION ",HW=" VOLUTE_HARDWARE_NAME;

    const uint16_t length = (uint16_t)(sizeof(INFO_PAYLOAD) - 1U);
    if(payload_capacity < length)
    {
        // Cannot happen: the payload is a compile-time constant, way below the dispatcher
        // scratch size. Defensive only.
        return ERR_BAD_ARGS;
    }

    memcpy(payload, INFO_PAYLOAD, length);
    *payload_length = length;
    return ERR_OK;
}

CommandError_t cmd_set_mode(const CommandMessage_t* request,
                            char* payload,
                            uint16_t payload_capacity,
                            uint16_t* payload_length)
{
    // Pre-wired dependency: the config module owns the single firmware instance.
    struct Config* config = config_get();

    // Args grammar: auto | server (see the protocol doc)
    const char* applied_token = NULL;
    if(0 == strcmp(request->arguments, "auto"))
    {
        config->working_mode = AutoLogging;
        applied_token = "auto";
    }
    else if(0 == strcmp(request->arguments, "server"))
    {
        config->working_mode = ServerMode;
        applied_token = "server";
    }
    else
    {
        return ERR_BAD_ARGS;
    }

    // NOTE: SET_MODE must terminate any active paginated transfer session (protocol doc).
    // No session subsystem yet: nothing to kill so far.

    // OK payload: the applied mode token
    const uint16_t length = (uint16_t)strlen(applied_token);
    if(payload_capacity < length)
    {
        // Cannot happen: the token is a compile-time constant, way below the dispatcher
        // scratch size. Defensive only.
        return ERR_BAD_ARGS;
    }

    memcpy(payload, applied_token, length);
    *payload_length = length;
    return ERR_OK;
}
