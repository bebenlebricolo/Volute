#ifndef CONFIG_HEADER
#define CONFIG_HEADER

#ifdef __cplusplus
extern "C" {
#endif

#include <stdbool.h>
#include <stdint.h>

/**
 * @brief Default smoothing window size (number of samples).
 * @note mirrors SLIDING_WINDOW_BUFFER_SIZE from the sliding window module: kept here as
 *  a plain macro so this header stays pure C (the sliding window header is still C++ for
 *  now).
 */
#define CONFIG_DEFAULT_SMOOTHING_WINDOW_SIZE (5U)

// ######################################## Working mode enum #######################################

/**
 * @brief Depicts the various working modes of the Pico thermocouple logger.
 */
typedef enum
{
    MODE_AUTO_LOGGING = 0,  // default: log temperature every READ_INTERVAL_MS
    MODE_SERVER,            // log nothing, wait for a request from the Bluetooth (or USB/PC) host
    MODE_UNKNOWN,           // used as an enum fallback value (and an enum END sentinel value for bound checks)
} working_modes_t;

/**
 * @brief internal working modes lookup table.
 * Used to get a direct reference to const string buffers (when iterating over values)
 */
extern const char* working_modes_lookup[MODE_UNKNOWN + 1];

/**
 * @brief Converts a working_modes_t enum to its string version.
 * If conversion fails, the output pointer is left untouched.
 *
 * @param[in]  mode     : mode enum value.
 * @param[out] mode_str : receives the lookup table string (only modified when conversion is successful) - null terminated
 * @return true conversion succeeded ; false when it fails.
 */
bool working_mode_to_string(working_modes_t mode, const char** mode_str);

/**
 * @brief Converts a refresh working modes value from its string form into its enum form.
 * The match is case-insensitive and must cover the whole input string.
 *
 * @param[in] str_length : input mode string length
 * @param[in] mode_str   : mode string buffer
 * @param[out] mode      : output enum form after conversion (left untouched on failure)
 * @return true conversion succeeded ; otherwise false
 */
bool working_mode_from_string(uint8_t str_length, const char* mode_str, working_modes_t* const mode);

// ######################################## Refresh rates enum #######################################

/**
 * @brief Used to configure sensor refresh rates (samples per second) for the logger.
 *
 */
typedef enum
{
    REFRESH_RATE_STOPPED = 0, // Default, but never used.
    REFRESH_RATE_60S,
    REFRESH_RATE_30S,
    REFRESH_RATE_20S,
    REFRESH_RATE_10S,
    REFRESH_RATE_5S,
    REFRESH_RATE_1HZ,
    REFRESH_RATE_2HZ,
    REFRESH_RATE_4HZ, // max rate of the MAX6675
    REFRESH_RATE_UNKNOWN // default value, used for bound checks and error handling
} refresh_rates_t;

/**
 * @brief Converts a refresh_rates_t enum to its string version.
 * If conversion fails, the output pointer is left untouched.
 *
 * @param[in]  rate     : rate enum value.
 * @param[out] rate_str : receives the lookup table string (only modified when conversion is successful) - null terminated
 * @return true conversion succeeded ; false when it fails.
 */
bool refresh_rate_to_string(refresh_rates_t rate, const char** rate_str);

/**
 * @brief Converts a refresh rate value from its string form into its enum form.
 * The match is case-insensitive and must cover the whole input string.
 *
 * @param[in] str_length : input rate string length
 * @param[in] rate_str   : rate string buffer
 * @param[out] rate      : output enum form after conversion (left untouched on failure)
 * @return true conversion succeeded ; otherwise false
 */
bool refresh_rate_from_string(uint8_t str_length, const char* rate_str, refresh_rates_t* const rate);

// ######################################## Auto Logging rates enum #######################################

/**
 * @brief Used to configure the logging rates (samples per second) for the logger in MODE_AUTO_LOGGING mode.
 */
typedef enum
{
    LOGGING_RATE_STOPPED = 0, // Default, but never used.
    LOGGING_RATE_60S,
    LOGGING_RATE_30S,
    LOGGING_RATE_20S,
    LOGGING_RATE_10S,
    LOGGING_RATE_5S,
    LOGGING_RATE_1HZ,
    LOGGING_RATE_2HZ,
    LOGGING_RATE_4HZ, // max rate of the MAX6675
    LOGGING_RATE_UNKNOWN // default value, used for bound checks and error handling
} auto_logging_rates_t;

/**
 * @brief Converts an auto_logging_rate enum to its string version.
 * If conversion fails, the string buffer is left untouched.
 * @param[in]  rate     : rate enum value.
 * @param[out] rate_str : receives the lookup table string (only modified when conversion is successful) - null terminated
 * @return true conversion succeeded ; false when it fails.
 */
bool auto_logging_rate_to_string(auto_logging_rates_t rate, const char** rate_str);

/**
 * @brief Converts an auto_logging_rate value from its string form into its enum form.
 *
 * @param[in] str_length : input rate string buffer length
 * @param[in] rate_str   : rate string buffer
 * @param[out] rate      : output enum form after conversion
 * @return true conversion succeeded ; otherwise false
 */
bool auto_logging_rate_from_string(uint8_t str_length, const char* rate_str, auto_logging_rates_t* const rate);


/**
 * @brief Configuration structure for the application firmware.
 * @note plain C struct: the firmware defaults are set on the single instance owned by
 *  the config module (see config.c).
 */
typedef struct
{
    uint8_t smoothing_window_size;          // Size of the smoothing window (number of samples)
    bool smoothing_enabled;                 // Whether smoothing (sliding window) is enabled or not
    refresh_rates_t sensor_refresh_rate;    // Sensor refresh rate in Hz (samples per second)
    auto_logging_rates_t auto_logging_rate; // Logging rate in Hz (samples per second)
    working_modes_t working_mode;           // Current working mode of the logger
} config_t;

/**
 * @brief Typed access to the single firmware configuration instance.
 * The config module owns the instance (see config.c): application-side code (command handlers, main loop)
 * pulls it through this accessor instead of sharing raw globals.
 *
 * @note single cooperative execution context (no ISR/RTOS access).
 * @return the firmware configuration instance
 */
config_t* config_get(void);

/**
 * @brief inits the configuration structure to its defaults
 */
void config_init(config_t * const conf);

#ifdef __cplusplus
}
#endif

#endif // CONFIG_HEADER
