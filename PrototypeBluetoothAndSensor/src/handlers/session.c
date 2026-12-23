// Paginated transfer session: single instance owned by this module (see session.h).
// Pure C, like the other application modules: handlers and dispatcher reach it through
// the session.h accessors, never through shared globals.

#include "session.h"

#include <string.h>

// ############################################################################################################
// ####################################### Local static variables ###############################################
// ############################################################################################################

static session_event_handlers_t event_handler =
{
    .session_cleared_event = NULL,
    .session_opened_event = NULL
};

// Persisted command session
static command_session_t command_session = {0};

// ############################################################################################################
// ####################################### Public functions #####################################################
// ############################################################################################################

command_session_t* session_get(void)
{
    return &command_session;
}

bool session_event_handlers_config(const session_event_handlers_t * const handlers)
{
    if(NULL == handlers)
    {
        return false;
    }

    event_handler.session_cleared_event = handlers->session_cleared_event;
    event_handler.session_opened_event = handlers->session_opened_event;
    return true;
}

bool session_event_handlers_clear(void)
{
    event_handler.session_cleared_event = NULL;
    event_handler.session_opened_event = NULL;
    return true;
}


bool session_is_active(void)
{
    return command_session.active;
}

command_t session_owner_command(void)
{
    return command_session.command;
}

void session_notify_session_created(void)
{
    if(NULL != event_handler.session_opened_event)
    {
        event_handler.session_opened_event();
    }
}

void session_clear(bool notify)
{
    command_session.active = false;
    command_session.command = CMD_UNKNOWN;

    // Clears the current session pending data
    memset(&command_session.data, 0, sizeof(pending_data_t));

    if(true == notify && NULL != event_handler.session_cleared_event)
    {
        event_handler.session_cleared_event();
    }
}
