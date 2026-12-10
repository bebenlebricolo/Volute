#include "command_resolver.h"

#include "stdint.h"
#include "string.h"

/**
 * @brief command lookup table implementation
 */
const char* const CommandHandler_Lookup[COMMAND_UNKNOWN] =
{
    [SetMode] = "SET_MODE",
    [GetStatus] = "GET_STATUS",
    [GetTemp] = "GET_TEMP",
    [GetInfo] = "GET_INFO",
    [GetTempUncalibrated] = "GET_TEMP_UNCAL",
    [SetCurrentTemperature] = "SET_TEMP_CAL",
    [SetSensorRefreshRate] = "SET_SENSOR_RATE",
    [GetRefreshRate] = "GET_SENSOR_RATE",
    [SetSlidingWindowSize] = "SET_WINDOW_SIZE",
    [GetSlidingWindowSize] = "GET_WINDOW_SIZE",
    [UseSmoothing] = "USE_SMOOTHING",
    [GetLoggingRate] = "GET_LOG_RATE",
    [SetLoggingRate] = "SET_LOG_RATE",
    [GetTemperaturesSingleSample] = "GET_TEMP_SAMPLE",
    [GetTemperaturesRange] = "GET_TEMP_RANGE",
    [SetRtcTime] = "SET_TIME",
    [ClearMemory] = "CLEAR_MEMORY",
};

/**
 * @brief message type lookup table implementation
 */
const char* const MessageType_Lookup[MESSAGE_TYPE_UNKNOWN] =
{
    [MESSAGE_TYPE_COMMAND] = "CMD",
    [MESSAGE_TYPE_NEXT] = "NEXT",
    [MESSAGE_TYPE_OK] = "OK",
    [MESSAGE_TYPE_ERROR] = "ERR",
    [MESSAGE_TYPE_EVENT] = "EVT",
};

/**
 * @brief command error lookup table implementation
 * @note ERR_OK (success marker) and ERR__COMMON_END (sentinel) are deliberately left
 * without a wire name: an ERR frame always carries an actual error code.
 * Command-specific codes are appended after the sentinel.
 */
const char* const CommandError_Lookup[ERROR_UNKNOWN] =
{
    [ERR_BAD_ARGS] = "BAD_ARGS",
    [ERR_BAD_STATE] = "BAD_STATE",
    [ERR_RANGE_LOST] = "RANGE_LOST",
    [ERR_NOT_FOUND] = "NOT_FOUND",
    [ERR_UNKNOWN_CMD] = "UNKNOWN_CMD",
    [ERR_BUSY] = "BUSY",
    [ERR_NOT_IMPLEMENTED] = "NOT_IMPLEMENTED",
};

bool command_resolver_get_command_name(const Command_t command, char const**  name)
{
    // Reject commands
    if(command >= COMMAND_UNKNOWN)
    {
        return false;
    }

    *name = CommandHandler_Lookup[command];
    return true;
}


Command_t command_resolver_decode_command(const char* name)
{
    // Linear search
    for(uint8_t i = SetMode ; i < COMMAND_UNKNOWN ; i++)
    {
        const char* candidate = CommandHandler_Lookup[i];

        if(strcmp(candidate, name) == 0)
        {
            return (Command_t) i;
        }
    }

    return COMMAND_UNKNOWN;
}

bool command_resolver_get_message_type_name(const MessageType_t type, char const** name)
{
    // Reject commands
    if(type >= MESSAGE_TYPE_UNKNOWN)
    {
        return false;
    }

    *name = MessageType_Lookup[type];
    return true;
}

MessageType_t command_resolver_decode_message_type(const char* name)
{
    // Linear search
    for(uint8_t i = MESSAGE_TYPE_COMMAND ; i < MESSAGE_TYPE_UNKNOWN ; i++)
    {
        const char* candidate = MessageType_Lookup[i];

        if(strcmp(candidate, name) == 0)
        {
            return (MessageType_t) i;
        }
    }

    return MESSAGE_TYPE_UNKNOWN;
}

bool command_resolver_get_error_name(const CommandError_t error, char const ** name)
{
    // Reject unknown errors and slots without a wire name (success marker, sentinel)
    if((error >= ERROR_UNKNOWN) || (CommandError_Lookup[error] == NULL))
    {
        return false;
    }

    *name = CommandError_Lookup[error];
    return true;
}

CommandError_t command_resolver_decode_error(const char* name)
{
    // Linear search
    for(uint8_t i = ERR_OK ; i < ERROR_UNKNOWN ; i++)
    {
        const char* candidate = CommandError_Lookup[i];

        if((candidate != NULL) && (strcmp(candidate, name) == 0))
        {
            return (CommandError_t) i;
        }
    }

    return ERROR_UNKNOWN;
}