// Application-layer command handlers: pre-wired to the application modules
// (see command_handlers.h). Pure C (the application modules such as the config module
// are C too): the handler table in command_handler_table.c references them directly.

#include "command_handlers.h"
#include "config.h"
#include "session.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

// ############################################################################################################
// ####################################### Macros and definitions #############################################
// ############################################################################################################

// Identity of the protocol/firmware pair (see the CMD_GET_INFO entry of the protocol doc).
// String macros carry no parentheses: they must concatenate with adjacent literals.
#define VOLUTE_PROTOCOL_VERSION "1"
#define VOLUTE_FIRMWARE_VERSION "0.1.0"
#define VOLUTE_HARDWARE_NAME "PICO"

#define PAGINATED_SESSION_STR "PAGINATED"
#define NON_PAGINATED_SESSION_STR "NORMAL"

// ############################################################################################################
// ####################################### Enum to string maps ################################################
// ############################################################################################################




/**
 * @brief Enum to string lookup table used to convert the working_mode_t enum into its string version
 */
static const char* mode_lookup[MODE_UNKNOWN] = {[MODE_AUTO_LOGGING] = "AUTO", [MODE_SERVER] = "SERVER"};

/**
 * @brief Enum to string lookup table used to convert the refresh_rate_t enum into its string version
 */
static const char* const refresh_rate_lookup[] = {
    [REFRESH_RATE_STOPPED] = "STOPPED",
    [REFRESH_RATE_60S] = "60S",
    [REFRESH_RATE_30S] = "30S",
    [REFRESH_RATE_20S] = "20S",
    [REFRESH_RATE_10S] = "10S",
    [REFRESH_RATE_5S] = "5S",
    [REFRESH_RATE_1HZ] = "1HZ",
    [REFRESH_RATE_2HZ] = "2HZ",
    [REFRESH_RATE_4HZ] = "4HZ",
};

#define REFRESH_RATE_LOOKUP_COUNT (sizeof(refresh_rate_lookup) / sizeof(refresh_rate_lookup[0]))

/**
 * @brief Enum to string lookup table used to convert the logging_rate_t enum into its string version
 */
static const char* const auto_logging_rates_lookup[] = {
    [LOGGING_RATE_STOPPED] = "STOPPED",
    [LOGGING_RATE_60S] = "60S",
    [LOGGING_RATE_30S] = "30S",
    [LOGGING_RATE_20S] = "20S",
    [LOGGING_RATE_10S] = "10S",
    [LOGGING_RATE_5S] = "5S",
    [LOGGING_RATE_1HZ] = "1HZ",
    [LOGGING_RATE_2HZ] = "2HZ",
    [LOGGING_RATE_4HZ] = "4HZ",
};

#define AUTO_LOGGING_RATES_LOOKUP_COUNT (sizeof(auto_logging_rates_lookup) / sizeof(auto_logging_rates_lookup[0]))

// ############################################################################################################
// ############################### Local static functions declarations ########################################
// ############################################################################################################

/**
 * @brief Converts an auto_logging_rate enum to its string version.
 * If conversion fails, the string buffer is left untouched.
 * @param[in]  rate     : rate enum value.
 * @param[out] rate_str : receives the lookup table string (only modified when conversion is successful) - null terminated
 * @return true conversion succeeded ; false when it fails.
 */
static bool logging_rate_to_string(auto_logging_rates_t rate, const char** rate_str);

/**
 * @brief Converts an auto_logging_rate value from its string form into its enum form.
 *
 * @param[in] str_length : input rate string buffer length
 * @param[in] rate_str   : rate string buffer
 * @param[out] rate      : output enum form after conversion
 * @return true conversion succeeded ; otherwise false
 */
static bool logging_rate_from_string(uint8_t str_length, const char* rate_str, auto_logging_rates_t* const rate);

/**
 * @brief Converts a refresh_rates_t enum to its string version.
 * If conversion fails, the output pointer is left untouched.
 *
 * @param[in]  rate     : rate enum value.
 * @param[out] rate_str : receives the lookup table string (only modified when conversion is successful) - null terminated
 * @return true conversion succeeded ; false when it fails.
 */
static bool refresh_rate_to_string(refresh_rates_t rate, const char** rate_str);

/**
 * @brief Converts a refresh rate value from its string form into its enum form.
 * The match is case-insensitive and must cover the whole input string.
 *
 * @param[in] str_length : input rate string length
 * @param[in] rate_str   : rate string buffer
 * @param[out] rate      : output enum form after conversion (left untouched on failure)
 * @return true conversion succeeded ; otherwise false
 */
static bool refresh_rate_from_string(uint8_t str_length, const char* rate_str, refresh_rates_t* const rate);

/**
 * @brief Writes an empty payload (basically resets the payload length to zero and calls it a day)
 *
 * @param payload_length
 * @return command_error_t
 */
static command_error_t write_empty_payload(uint16_t* payload_length);

// ############################################################################################################
// ################################# Command handlers implementation ##########################################
// ############################################################################################################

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

    // CMD_SET_MODE must terminate any active paginated transfer session (protocol doc).
    session_clear();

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

// ---------------------------------------------------------------------------
// Status / paginated session
// ---------------------------------------------------------------------------

command_error_t cmd_get_status(const command_message_t* request, char* payload, uint16_t payload_capacity, uint16_t* payload_length)
{
    // Request buffer does not need further analysis here.
    (void)request;

    // Pre-wired dependency: the config module owns the single firmware instance.
    const config_t* config = config_get();

    const char* mode_token = "UNKNOWN";
    if(config->working_mode == MODE_AUTO_LOGGING)
    {
        mode_token = mode_lookup[MODE_AUTO_LOGGING];
    }
    else if(config->working_mode == MODE_SERVER)
    {
        mode_token = mode_lookup[MODE_SERVER];
    }

    // The config holds a single refresh rate / window size / smoothing flag shared by both
    // probes: TEMP1/TEMP2 mirror it until per-sensor config lands.
    const char* rate = "UNKNOWN"; // fallback for an out-of-table enum value (cannot happen)
    (void)refresh_rate_to_string(config->sensor_refresh_rate, &rate);
    const unsigned window = config->smoothing_window_size;
    const unsigned smooth = config->smoothing_enabled ? 1U : 0U;

    const int written = snprintf(payload,
                                 payload_capacity,
                                 "MODE=%s,TEMP1_RATE=%s,TEMP2_RATE=%s,TEMP1_WINDOW=%u,TEMP2_WINDOW=%u,TEMP1_SMOOTH=%u,TEMP2_SMOOTH=%u",
                                 mode_token,
                                 rate,
                                 rate,
                                 window,
                                 window,
                                 smooth,
                                 smooth);
    if((written < 0) || ((uint32_t)written >= payload_capacity))
    {
        // Cannot happen: payloads are short, way below the dispatcher scratch size. Defensive only.
        return CMD_ERR_BAD_ARGS;
    }
    *payload_length = (uint16_t)written;
    return CMD_ERR_OK;
}

command_error_t cmd_is_paginated_session(const command_message_t* request, char* payload, uint16_t payload_capacity, uint16_t* payload_length)
{
    // Request buffer does not need further analysis here.
    (void)request;

    // Payload selection
    bool session_active = session_is_active();
    const char* payload_str = PAGINATED_SESSION_STR;
    if(false == session_active)
    {
        payload_str = NON_PAGINATED_SESSION_STR;
    }

    const int written = snprintf(payload, payload_capacity, "%s", payload_str);
    if((written < 0) || ((uint32_t)written >= payload_capacity))
    {
        // Cannot happen: the payload is a compile-time constant, way below the dispatcher
        // scratch size. Defensive only.
        return CMD_ERR_BAD_ARGS;
    }
    *payload_length = (uint16_t)written;
    return CMD_ERR_OK;
}

command_error_t cmd_cancel_paginated_session(const command_message_t* request, char* payload, uint16_t payload_capacity, uint16_t* payload_length)
{
    // None of those arguments are used by design.
    (void)request;
    (void)payload;
    (void)payload_capacity;

    session_clear(); // kills the active paginated session, if any
    return write_empty_payload(payload_length);
}

// ---------------------------------------------------------------------------
// Sensor refresh rate
// ---------------------------------------------------------------------------

command_error_t cmd_set_sensors_refresh_rate(const command_message_t* request, char* payload, uint16_t payload_capacity, uint16_t* payload_length)
{
    // None of those arguments are used by design.
    (void)payload;
    (void)payload_capacity;

    // Multi-sensor assignment form (TEMP1=4HZ, TEMP2=2HZ, ...): recognized by the grammar but
    // needs per-sensor config, which does not exist yet. Checked FIRST: such args fail the
    // single-token conversion below and would otherwise be reported as BAD_ARGS.
    if((request->args_length != 0U) && (NULL != strchr(request->arguments, '=')))
    {
        return CMD_ERR_NOT_IMPLEMENTED;
    }

    // Both-sensors form only: a single rate token.
    refresh_rates_t rate;
    const bool conversion_status = refresh_rate_from_string((uint8_t)request->args_length, request->arguments, &rate);
    if((request->args_length == 0U) || (false == conversion_status) || (REFRESH_RATE_STOPPED == rate))
    {
        return CMD_ERR_BAD_ARGS;
    }

    config_get()->sensor_refresh_rate = rate;
    return write_empty_payload(payload_length);
}

command_error_t cmd_get_sensors_refresh_rate(const command_message_t* request, char* payload, uint16_t payload_capacity, uint16_t* payload_length)
{
    (void)request;

    const config_t* config = config_get();
    const char* rate = "UNKNOWN"; // fallback for an out-of-table enum value (cannot happen)
    (void)refresh_rate_to_string(config->sensor_refresh_rate, &rate);
    const int written = snprintf(payload, payload_capacity, "RATE_TEMP1=%s,RATE_TEMP2=%s", rate, rate);
    if((written < 0) || ((uint32_t)written >= payload_capacity))
    {
        // Cannot happen: payloads are short, way below the dispatcher scratch size. Defensive only.
        return CMD_ERR_BAD_ARGS;
    }
    *payload_length = (uint16_t)written;
    return CMD_ERR_OK;
}

// ---------------------------------------------------------------------------
// Sliding window size
// ---------------------------------------------------------------------------

command_error_t cmd_set_sensors_sliding_window_size(const command_message_t* request,
                                                    char* payload,
                                                    uint16_t payload_capacity,
                                                    uint16_t* payload_length)
{
    (void)payload;
    (void)payload_capacity;

    // Multi-sensor assignment form (TEMPX=5, ...): recognized by the grammar but needs
    // per-sensor config, which does not exist yet.
    if((request->args_length != 0U) && (strchr(request->arguments, '=') != NULL))
    {
        return CMD_ERR_NOT_IMPLEMENTED;
    }

    // Both-sensors form only: a single integer sample count.
    char* end = NULL;
    const unsigned long size = strtoul(request->arguments, &end, 10);
    if((request->args_length == 0U) || (end == request->arguments) || (*end != '\0') || (size == 0U) || (size > UINT8_MAX))
    {
        return CMD_ERR_BAD_ARGS;
    }

    // The config stores the window size; the live SlidingWindow instances (C++ module) are
    // meant to be resized from this value by the main loop. TODO: apply immediately through
    // a pure-C bridge over the sliding window module.
    config_get()->smoothing_window_size = (uint8_t)size;
    return write_empty_payload(payload_length);
}

command_error_t cmd_get_sensors_sliding_window_size(const command_message_t* request,
                                                    char* payload,
                                                    uint16_t payload_capacity,
                                                    uint16_t* payload_length)
{
    (void)request;

    const unsigned window = config_get()->smoothing_window_size;
    const int written = snprintf(payload, payload_capacity, "TEMP1=%u,TEMP2=%u", window, window);
    if((written < 0) || ((uint32_t)written >= payload_capacity))
    {
        // Cannot happen: payloads are short, way below the dispatcher scratch size. Defensive only.
        return CMD_ERR_BAD_ARGS;
    }
    *payload_length = (uint16_t)written;
    return CMD_ERR_OK;
}

// ---------------------------------------------------------------------------
// Smoothing enable/disable
// ---------------------------------------------------------------------------

command_error_t cmd_set_smoothing(const command_message_t* request, char* payload, uint16_t payload_capacity, uint16_t* payload_length)
{
    (void)payload;
    (void)payload_capacity;

    // Multi-sensor assignment form (TEMP1=<a>, TEMP2=<b>): recognized by the grammar but needs
    // per-sensor config, which does not exist yet.
    if((request->args_length != 0U) && (strchr(request->arguments, '=') != NULL))
    {
        return CMD_ERR_NOT_IMPLEMENTED;
    }

    // Both-sensors form only: "0" | "1".
    if(0 == strcasecmp(request->arguments, "0"))
    {
        config_get()->smoothing_enabled = false;
    }
    else if(0 == strcasecmp(request->arguments, "1"))
    {
        config_get()->smoothing_enabled = true;
    }
    else
    {
        return CMD_ERR_BAD_ARGS;
    }

    return write_empty_payload(payload_length);
}

command_error_t cmd_get_smoothing(const command_message_t* request, char* payload, uint16_t payload_capacity, uint16_t* payload_length)
{
    const unsigned smooth = config_get()->smoothing_enabled ? 1U : 0U;

    const char* format = NULL;
    if(request->args_length == 0U)
    {
        format = "TEMP1=%u,TEMP2=%u";
    }
    else if(0 == strcasecmp(request->arguments, "TEMP1"))
    {
        format = "TEMP1=%u";
    }
    else if(0 == strcasecmp(request->arguments, "TEMP2"))
    {
        format = "TEMP2=%u";
    }
    else
    {
        return CMD_ERR_BAD_ARGS;
    }

    // TEMP1/TEMP2 mirror the shared smoothing flag; both-sensor form passes it twice.
    const int written = (request->args_length == 0U) ? snprintf(payload, payload_capacity, format, smooth, smooth)
                                                     : snprintf(payload, payload_capacity, format, smooth);
    if((written < 0) || ((uint32_t)written >= payload_capacity))
    {
        // Cannot happen: payloads are short, way below the dispatcher scratch size. Defensive only.
        return CMD_ERR_BAD_ARGS;
    }
    *payload_length = (uint16_t)written;
    return CMD_ERR_OK;
}

// ---------------------------------------------------------------------------
// Auto-logging mode: logging rate
// ---------------------------------------------------------------------------

command_error_t cmd_get_logging_rate(const command_message_t* request, char* payload, uint16_t payload_capacity, uint16_t* payload_length)
{
    (void)request;

    const config_t* config = config_get();
    if(config->working_mode != MODE_AUTO_LOGGING)
    {
        return CMD_ERR_BAD_STATE;
    }

    const char* rate = "UNKNOWN"; // fallback for an out-of-table enum value (cannot happen)
    (void)logging_rate_to_string(config->auto_logging_rate, &rate);
    const int written = snprintf(payload, payload_capacity, "RATE=%s", rate);
    if((written < 0) || ((uint32_t)written >= payload_capacity))
    {
        // Cannot happen: payloads are short, way below the dispatcher scratch size. Defensive only.
        return CMD_ERR_BAD_ARGS;
    }
    *payload_length = (uint16_t)written;
    return CMD_ERR_OK;
}

command_error_t cmd_set_logging_rate(const command_message_t* request, char* payload, uint16_t payload_capacity, uint16_t* payload_length)
{
    (void)payload;
    (void)payload_capacity;

    if(config_get()->working_mode != MODE_AUTO_LOGGING)
    {
        return CMD_ERR_BAD_STATE;
    }

    auto_logging_rates_t rate;
    if((request->args_length == 0U) || !logging_rate_from_string((uint8_t)request->args_length, request->arguments, &rate) || (rate == LOGGING_RATE_STOPPED))
    {
        return CMD_ERR_BAD_ARGS;
    }

    config_get()->auto_logging_rate = rate;
    return write_empty_payload(payload_length);
}

// ---------------------------------------------------------------------------
// Drafts: subsystems not wired yet (ring buffer C bridge, paginated session, RTC, calibration)
// ---------------------------------------------------------------------------

command_error_t cmd_get_temp(const command_message_t* request, char* payload, uint16_t payload_capacity, uint16_t* payload_length)
{
    (void)request;
    (void)payload;
    (void)payload_capacity;

    // TODO: fetch the latest sample through a pure-C accessor over the ring buffer
    // (data/ring_buffer is a C++ module today).
    *payload_length = 0;
    return CMD_ERR_NOT_IMPLEMENTED;
}

command_error_t cmd_get_temp_uncalibrated(const command_message_t* request, char* payload, uint16_t payload_capacity, uint16_t* payload_length)
{
    (void)request;
    (void)payload;
    (void)payload_capacity;

    // TODO: same as cmd_get_temp, but with the raw (unfiltered) probe values.
    *payload_length = 0;
    return CMD_ERR_NOT_IMPLEMENTED;
}

command_error_t cmd_set_current_temperature(const command_message_t* request, char* payload, uint16_t payload_capacity, uint16_t* payload_length)
{
    (void)payload;
    (void)payload_capacity;

    // Validate the argument (Celsius reference temperature) even though the calibration
    // module is not wired yet.
    char* end = NULL;
    const double celsius = strtod(request->arguments, &end);
    if((request->args_length == 0U) || (end == request->arguments) || (*end != '\0') || (celsius < 0.0) || (celsius > 1024.0))
    {
        return CMD_ERR_BAD_ARGS;
    }

    // TODO: calibration module — stores the reference temperature and derives the probe
    // correction from it.
    *payload_length = 0;
    return CMD_ERR_NOT_IMPLEMENTED;
}

command_error_t cmd_get_temperatures_single_sample(const command_message_t* request,
                                                   char* payload,
                                                   uint16_t payload_capacity,
                                                   uint16_t* payload_length)
{
    (void)request;
    (void)payload;
    (void)payload_capacity;

    // TODO: decode the addressing args (TS=<t> | IDX=<n> | REF=OLDEST|NEWEST,N=<count>) and read
    // one sample row from the ring buffer through a pure-C bridge.
    *payload_length = 0;
    return CMD_ERR_NOT_IMPLEMENTED;
}

command_error_t cmd_get_temperatures_range(const command_message_t* request, char* payload, uint16_t payload_capacity, uint16_t* payload_length)
{
    (void)request;
    (void)payload;
    (void)payload_capacity;

    // TODO: paginated session subsystem (open session, serve pages on NEXT, RANGE_LOST guard)
    // plus the ring buffer C bridge.
    *payload_length = 0;
    return CMD_ERR_NOT_IMPLEMENTED;
}

command_error_t cmd_set_rtc_time(const command_message_t* request, char* payload, uint16_t payload_capacity, uint16_t* payload_length)
{
    (void)payload;
    (void)payload_capacity;

    // Validate the argument (unix epoch seconds) even though no RTC module is wired yet.
    char* end = NULL;
    const unsigned long epoch = strtoul(request->arguments, &end, 10);
    if((request->args_length == 0U) || (end == request->arguments) || (*end != '\0') || (epoch > UINT32_MAX))
    {
        return CMD_ERR_BAD_ARGS;
    }

    // TODO: RTC module (hardware/rtc is not driven anywhere yet).
    *payload_length = 0;
    return CMD_ERR_NOT_IMPLEMENTED;
}

command_error_t cmd_clear_memory(const command_message_t* request, char* payload, uint16_t payload_capacity, uint16_t* payload_length)
{
    (void)request;
    (void)payload;
    (void)payload_capacity;

    // TODO: clear the ring buffer through a pure-C bridge; must also terminate any active
    // paginated session via session_clear() (like CMD_SET_MODE, protocol doc).
    *payload_length = 0;
    return CMD_ERR_NOT_IMPLEMENTED;
}

// ############################################################################################################
// ########################## Local static functions implementations ###########################################
// ############################################################################################################

static bool refresh_rate_to_string(refresh_rates_t rate, const char** out_str)
{
    if(((size_t)rate >= REFRESH_RATE_LOOKUP_COUNT) || (refresh_rate_lookup[rate] == NULL))
    {
        return false; // out_str left untouched
    }
    *out_str = refresh_rate_lookup[rate];
    return true;
}

static bool refresh_rate_from_string(uint8_t str_length, const char* rate_str, refresh_rates_t* const rate)
{
    // Payload tokens are matched case-insensitively (protocol doc), on the exact input length.
    for(size_t i = 0; i < REFRESH_RATE_LOOKUP_COUNT; i++)
    {
        const char* token = refresh_rate_lookup[i];
        if((token != NULL) && (strlen(token) == str_length) && (0 == strncasecmp(rate_str, token, str_length)))
        {
            *rate = (refresh_rates_t)i;
            return true;
        }
    }
    return false;
}

static bool logging_rate_to_string(auto_logging_rates_t rate, const char** out_str)
{
    if(((size_t)rate >= AUTO_LOGGING_RATES_LOOKUP_COUNT) || (auto_logging_rates_lookup[rate] == NULL))
    {
        return false; // out_str left untouched
    }
    *out_str = auto_logging_rates_lookup[rate];
    return true;
}

static bool logging_rate_from_string(uint8_t str_length, const char* rate_str, auto_logging_rates_t* const rate)
{
    // Payload tokens are matched case-insensitively (protocol doc), on the exact input length.
    for(size_t i = 0; i < AUTO_LOGGING_RATES_LOOKUP_COUNT; i++)
    {
        const char* token = auto_logging_rates_lookup[i];
        if((token != NULL) && (strlen(token) == str_length) && (0 == strncasecmp(rate_str, token, str_length)))
        {
            *rate = (auto_logging_rates_t)i;
            return true;
        }
    }
    return false;
}

// SET/CANCEL ack: empty payload (protocol doc: OK|<NAME>|<SEQ> with an empty payload).
static command_error_t write_empty_payload(uint16_t* payload_length)
{
    *payload_length = 0;
    return CMD_ERR_OK;
}
