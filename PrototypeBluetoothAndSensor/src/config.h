#ifndef CONFIG_HEADER
#define CONFIG_HEADER

#ifdef __cplusplus
extern "C" {
#endif

#include <stdint.h>
#include <stdbool.h>

/**
 * @brief Default smoothing window size (number of samples).
 * @note mirrors SLIDING_WINDOW_BUFFER_SIZE from the sliding window module: kept here as
 *  a plain macro so this header stays pure C (the sliding window header is still C++ for
 *  now).
 */
#define CONFIG_DEFAULT_SMOOTHING_WINDOW_SIZE (5U)

/**
 * @brief Depicts the various working modes of the Pico thermocouple logger.
 */
typedef enum
{
  AUTO_LOGGING = 0, // default: log temperature every READ_INTERVAL_MS
  SERVER_MODE, // log nothing, wait for a request from the Bluetooth (or USB/PC) host
} working_modes_t;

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
} refresh_rates_t;

/**
 * @brief Used to configure the logging rates (samples per second) for the logger in AUTO_LOGGING mode.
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
} auto_logging_rates_t;


/**
 * @brief Configuration structure for the application firmware.
 * @note plain C struct: the firmware defaults are set on the single instance owned by
 *  the config module (see config.c).
 */
typedef struct
{
    uint8_t smoothing_window_size;                                  // Size of the smoothing window (number of samples)
    bool smoothing_enabled;                                         // Whether smoothing (sliding window) is enabled or not
    refresh_rates_t sensor_refresh_rate;                               // Sensor refresh rate in Hz (samples per second)
    auto_logging_rates_t auto_logging_rate;                             // Logging rate in Hz (samples per second)
    working_modes_t working_mode;                                      // Current working mode of the logger
} config_t;

/**
 * @brief Typed access to the single firmware configuration instance.
 * The config module owns the instance (see config.c): application-side code (command
 * handlers, main loop) pulls it through this accessor instead of sharing raw globals.
 * @note single cooperative execution context (no ISR/RTOS access).
 * @return the firmware configuration instance
 */
config_t* config_get(void);

#ifdef __cplusplus
}
#endif

#endif // CONFIG_HEADER
