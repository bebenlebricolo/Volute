// Paginated transfer session: single instance owned by this module (see session.h).
// Pure C, like the other application modules: handlers and dispatcher reach it through
// the session.h accessors, never through shared globals.

#include "session.h"

#include <string.h>

// ############################################################################################################
// ####################################### Local static variables ###############################################
// ############################################################################################################

// Persisted command session
static command_session_t command_session = {0};

// ############################################################################################################
// ####################################### Public functions #####################################################
// ############################################################################################################

command_session_t* session_get(void)
{
    return &command_session;
}

bool session_is_active(void)
{
    return command_session.active;
}

command_t session_owner_command(void)
{
    return command_session.command;
}

void session_clear(void)
{
    command_session.active = false;
    command_session.command = CMD_UNKNOWN;

    // Clears the current session pending data
    memset(&command_session.data, 0, sizeof(pending_data_t));
}
