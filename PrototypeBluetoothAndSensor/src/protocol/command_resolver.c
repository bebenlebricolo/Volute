#include "command_resolver.h"

#include "stdint.h"
#include "string.h"

/**
 * @brief command lookup table implementation
 */
const char* const command_handler_lookup[CMD_UNKNOWN] = {
    [CMD_SET_MODE] = "SET_MODE",
    [CMD_GET_STATUS] = "GET_STATUS",
    [CMD_GET_TEMP] = "GET_TEMP",
    [CMD_GET_INFO] = "GET_INFO",
    [CMD_IS_PAGINATED_SESSION] = "IS_PAGINATED_SESSION",
    [CMD_CANCEL_PAGINATED_SESSION] = "CANCEL_PAGINATED_SESSION",
    [CMD_GET_TEMP_UNCALIBRATED] = "GET_TEMP_UNCAL",
    [CMD_SET_CURRENT_TEMPERATURE] = "SET_TEMP_CAL",
    [CMD_SET_SENSOR_REFRESH_RATE] = "SET_SENSOR_RATE",
    [CMD_GET_SENSOR_REFRESH_RATE] = "GET_SENSOR_RATE",
    [CMD_SET_SLIDING_WINDOW_SIZE] = "SET_WINDOW_SIZE",
    [CMD_GET_SLIDING_WINDOW_SIZE] = "GET_WINDOW_SIZE",
    [CMD_SET_SMOOTHING] = "SET_SMOOTHING",
    [CMD_GET_SMOOTHING] = "GET_SMOOTHING",
    [CMD_GET_LOGGING_RATE] = "GET_LOG_RATE",
    [CMD_SET_LOGGING_RATE] = "SET_LOG_RATE",
    [CMD_GET_TEMPERATURES_SINGLE_SAMPLE] = "GET_TEMP_SAMPLE",
    [CMD_GET_TEMPERATURES_RANGE] = "GET_TEMP_RANGE",
    [CMD_SET_RTC_TIME] = "SET_TIME",
    [CMD_CLEAR_MEMORY] = "CLEAR_MEMORY",
};

/**
 * @brief message type lookup table implementation
 */
const char* const message_type_lookup[MESSAGE_TYPE_UNKNOWN] = {
    [MESSAGE_TYPE_COMMAND] = "CMD",
    [MESSAGE_TYPE_NEXT] = "NEXT",
    [MESSAGE_TYPE_OK] = "OK",
    [MESSAGE_TYPE_ERROR] = "ERR",
    [MESSAGE_TYPE_EVENT] = "EVT",
};

/**
 * @brief command error lookup table implementation
 * @note CMD_ERR_OK (success marker) and CMD_ERR__COMMON_END (sentinel) are deliberately left
 * without a wire name: an ERR frame always carries an actual error code.
 * Command-specific codes are appended after the sentinel.
 */
const char* const command_error_lookup[CMD_ERR_UNKNOWN] = {
    [CMD_ERR_BAD_ARGS] = "BAD_ARGS",
    [CMD_ERR_BAD_STATE] = "BAD_STATE",
    [CMD_ERR_UNINITIALIZED] = "UNINITIALIZED",

    [CMD_ERR_NOT_FOUND] = "NOT_FOUND",
    [CMD_ERR_BUSY] = "BUSY",
    [CMD_ERR_UNKNOWN_CMD] = "UNKNOWN_CMD",

    [CMD_ERR_RANGE_LOST] = "RANGE_LOST",
    [CMD_ERR_PAGINATED_SESSION_OPEN] = "SESSION_ALREADY_OPENED",

    [CMD_ERR_NOT_IMPLEMENTED] = "NOT_IMPLEMENTED",
};

bool command_resolver_get_command_name(const command_t command, char const** name)
{
    // Reject unknown commands and slots without a wire name
    if((command >= CMD_UNKNOWN) || (command_handler_lookup[command] == NULL))
    {
        return false;
    }

    *name = command_handler_lookup[command];
    return true;
}

command_t command_resolver_decode_command(const char* name)
{
    // Linear search
    for(uint8_t i = CMD_SET_MODE; i < CMD_UNKNOWN; i++)
    {
        const char* candidate = command_handler_lookup[i];

        if((candidate != NULL) && (strcmp(candidate, name) == 0))
        {
            return (command_t)i;
        }
    }

    return CMD_UNKNOWN;
}

bool command_resolver_get_message_type_name(const message_type_t type, char const** name)
{
    // Reject commands
    if(type >= MESSAGE_TYPE_UNKNOWN)
    {
        return false;
    }

    *name = message_type_lookup[type];
    return true;
}

message_type_t command_resolver_decode_message_type(const char* name)
{
    // Linear search
    for(uint8_t i = MESSAGE_TYPE_COMMAND; i < MESSAGE_TYPE_UNKNOWN; i++)
    {
        const char* candidate = message_type_lookup[i];

        if(strcmp(candidate, name) == 0)
        {
            return (message_type_t)i;
        }
    }

    return MESSAGE_TYPE_UNKNOWN;
}

bool command_resolver_get_error_name(const command_error_t error, char const** name)
{
    // Reject unknown errors and slots without a wire name (success marker, sentinel)
    if((error >= CMD_ERR_UNKNOWN) || (command_error_lookup[error] == NULL))
    {
        return false;
    }

    *name = command_error_lookup[error];
    return true;
}

command_error_t command_resolver_decode_error(const char* name)
{
    // Linear search
    for(uint8_t i = CMD_ERR_OK; i < CMD_ERR_UNKNOWN; i++)
    {
        const char* candidate = command_error_lookup[i];

        if((candidate != NULL) && (strcmp(candidate, name) == 0))
        {
            return (command_error_t)i;
        }
    }

    return CMD_ERR_UNKNOWN;
}