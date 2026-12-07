#ifndef CONFIG_HEADER
#define CONFIG_HEADER

#include <stdint.h>
#include "filters/sliding_window.h"

/**
 * @brief Depicts the various working modes of the Pico thermocouple logger.
 */
enum WorkingModes
{
  AutoLogging = 0, // default: log temperature every READ_INTERVAL_MS
  ServerMode, // log nothing, wait for a request from the Bluetooth (or USB/PC) host
};

/**
 * @brief Used to configure sensor refresh rates (samples per second) for the logger.
 *
 */
enum RefreshRates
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
};

/**
 * @brief Used to configure the logging rates (samples per second) for the logger in AutoLogging mode.
 */
enum AutoLoggingRates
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
};


/**
 * @brief Configuration structure for the application firmware.
 */
struct Config
{
    uint8_t smoothing_window_size = SLIDING_WINDOW_BUFFER_SIZE;     // Size of the smoothing window (number of samples)
    bool smoothing_enabled = true;                                  // Whether smoothing (sliding window) is enabled or not
    RefreshRates sensor_refresh_rate = RefreshRate_4Hz;             // Sensor refresh rate in Hz (samples per second)
    AutoLoggingRates auto_logging_rate = LoggingRate_1Hz;           // Logging rate in Hz (samples per second)
    WorkingModes working_mode = AutoLogging;                        // Current working mode of the logger
};

/**
 * @brief Typed access to the single firmware configuration instance.
 * The config module owns the instance (see config.cpp): application-side code (command
 * handlers, main loop) pulls it through this accessor instead of sharing raw globals.
 * @note single cooperative execution context (no ISR/RTOS access).
 * @return the firmware configuration instance
 */
Config* config_get(void);

#endif // CONFIG_HEADER