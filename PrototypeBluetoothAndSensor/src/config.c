// Config module: owns the single firmware configuration instance.
// Application-side code (command handlers, main loop) accesses it through config_get()
// (typed accessor), never through a shared global.

#include <stddef.h>
#include <string.h>

#include "config.h"

// ############################################################################################################
// ####################################### Enum to string maps ################################################
// ############################################################################################################

/**
 * @brief Enum to string lookup table used to convert the working_mode_t enum into its string version
 */
const char* working_modes_lookup[MODE_UNKNOWN + 1] =
 {
    [MODE_AUTO_LOGGING] = "AUTO",
    [MODE_SERVER] = "SERVER",
    [MODE_UNKNOWN] = "UNKNOWN"
};

#define WORKING_MODES_LOOKUP_COUNT (sizeof(working_modes_lookup) / sizeof(working_modes_lookup[0]))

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
    [REFRESH_RATE_UNKNOWN] = "UNKNOWN",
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
    [LOGGING_RATE_UNKNOWN] = "UNKNOWN",
};

#define AUTO_LOGGING_RATES_LOOKUP_COUNT (sizeof(auto_logging_rates_lookup) / sizeof(auto_logging_rates_lookup[0]))

// ############################################################################################################
// ########################################## Static variables ################################################
// ############################################################################################################


// Single firmware configuration instance, initialized with the firmware defaults
// (designated initializers: robust to field reordering).
static config_t instance = {
    .smoothing_window_size = CONFIG_DEFAULT_SMOOTHING_WINDOW_SIZE,
    .smoothing_enabled = true,
    .sensor_refresh_rate = REFRESH_RATE_4HZ,
    .auto_logging_rate = LOGGING_RATE_1HZ,
    .working_mode = MODE_AUTO_LOGGING,
};

// ############################################################################################################
// ########################################## Public API implementation #######################################
// ############################################################################################################

config_t* config_get(void)
{
    return &instance;
}

// ######################################## Refresh rates enum #######################################

bool refresh_rate_to_string(refresh_rates_t rate, const char** out_str)
{
    if(((uint8_t)rate >= REFRESH_RATE_LOOKUP_COUNT))
    {
        return false; // out_str left untouched
    }
    *out_str = refresh_rate_lookup[rate];
    return true;
}

bool refresh_rate_from_string(uint8_t str_length, const char* rate_str, refresh_rates_t* const rate)
{
    // Payload tokens are matched case-insensitively (protocol doc), on the exact input length.
    for(uint8_t i = 0; i < REFRESH_RATE_LOOKUP_COUNT; i++)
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

// ######################################## Auto Logging rates enum #######################################

bool auto_logging_rate_to_string(auto_logging_rates_t rate, const char** out_str)
{
    if(((uint8_t)rate >= AUTO_LOGGING_RATES_LOOKUP_COUNT))
    {
        return false; // out_str left untouched
    }
    *out_str = auto_logging_rates_lookup[rate];
    return true;
}

bool auto_logging_rate_from_string(uint8_t str_length, const char* rate_str, auto_logging_rates_t* const rate)
{
    // Payload tokens are matched case-insensitively (protocol doc), on the exact input length.
    for(uint8_t i = 0; i < AUTO_LOGGING_RATES_LOOKUP_COUNT; i++)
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

// ######################################## Working mode enum #######################################

bool working_mode_to_string(working_modes_t rate, const char** out_str)
{
    if(((uint8_t)rate >= WORKING_MODES_LOOKUP_COUNT))
    {
        return false; // out_str left untouched
    }
    *out_str = working_modes_lookup[rate];
    return true;
}

bool working_mode_from_string(uint8_t str_length, const char* mode_str, working_modes_t* const mode)
{
    // Payload tokens are matched case-insensitively (protocol doc), on the exact input length.
    for(uint8_t i = 0; i < WORKING_MODES_LOOKUP_COUNT; i++)
    {
        const char* token = working_modes_lookup[i];
        if((token != NULL)
        && (strlen(token) == str_length)
        && (0 == strncasecmp(mode_str, token, str_length)))
        {
            *mode = (working_modes_t)i;
            return true;
        }
    }
    return false;
}

void config_init(config_t * const conf)
{
    conf->auto_logging_rate = LOGGING_RATE_1HZ;
    conf->sensor_refresh_rate = REFRESH_RATE_4HZ;
    conf->smoothing_enabled = true;

    // FIXME: redundant with the app_context s1 and s2 sliding window objects
    conf->smoothing_window_size = 5U;

    conf->working_mode = MODE_AUTO_LOGGING;
}