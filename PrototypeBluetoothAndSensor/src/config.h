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
  AutoLogging = 0, // default: log temperature every READ_INTERVAL_MS
  ServerMode, // log nothing, wait for a request from the Bluetooth (or USB/PC) host
} WorkingModes;

/**
 * @brief Used to configure sensor refresh rates (samples per second) for the logger.
 *
 */
typedef enum
{
  RefreshRate_Stopped = 0, // Default, but never used.
  RefreshRate_60s,
  RefreshRate_30s,
  RefreshRate_20s,
  RefreshRate_10s,
  RefreshRate_5s,
  RefreshRate_1Hz,
  RefreshRate_2Hz,
  RefreshRate_4Hz, // max rate of the MAX6675
} RefreshRates;

/**
 * @brief Used to configure the logging rates (samples per second) for the logger in AutoLogging mode.
 */
typedef enum
{
  LoggingRate_Stopped = 0, // Default, but never used.
  LoggingRate_60s,
  LoggingRate_30s,
  LoggingRate_20s,
  LoggingRate_10s,
  LoggingRate_5s,
  LoggingRate_1Hz,
  LoggingRate_2Hz,
  LoggingRate_4Hz, // max rate of the MAX6675
} AutoLoggingRates;


/**
 * @brief Configuration structure for the application firmware.
 * @note plain C struct: the firmware defaults are set on the single instance owned by
 *  the config module (see config.c).
 */
typedef struct
{
    uint8_t smoothing_window_size;                                  // Size of the smoothing window (number of samples)
    bool smoothing_enabled;                                         // Whether smoothing (sliding window) is enabled or not
    RefreshRates sensor_refresh_rate;                               // Sensor refresh rate in Hz (samples per second)
    AutoLoggingRates auto_logging_rate;                             // Logging rate in Hz (samples per second)
    WorkingModes working_mode;                                      // Current working mode of the logger
} Config;

/**
 * @brief Typed access to the single firmware configuration instance.
 * The config module owns the instance (see config.c): application-side code (command
 * handlers, main loop) pulls it through this accessor instead of sharing raw globals.
 * @note single cooperative execution context (no ISR/RTOS access).
 * @return the firmware configuration instance
 */
Config* config_get(void);

#ifdef __cplusplus
}
#endif

#endif // CONFIG_HEADER
