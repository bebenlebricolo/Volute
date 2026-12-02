#ifndef COMMAND_HEADER
#define COMMAND_HEADER


/**
 * @brief Depicts the various working modes of the Pico thermocouple logger.
 */
enum WorkingModes
{
  AutoLogging = 0, // default: log temperature every READ_INTERVAL_MS
  ServerMode, // log nothing, wait for a request from the Bluetooth (or USB/PC) host
};

enum Commands
{
  SetMode = 0,           // set the working mode (AutoLogging or ServerMode)

  GetStatus,             // request the current status (button state, probe connection state)

  // May conflict a little bit with the ServerMode request modes
  GetTemp,               // request the current temperature readings
  GetTempUncalibrated,   // Reads the raw temperature in Celsius before correction is applied.

  /**
   * @brief Used for calibration: sets a known-good temperature, can target all probes or a single one.
   *
   * Allows to set a single probe current temperature (and derive a working calibration for this sensor)
   * Can be used to set the temperature for one or both sensors at once.
   */
  SetCurrentTemperature,

  /**
   * @brief Sets the sensor refresh rate.
   *
   * This will indeed change the speed at which the internal FIFO fills up
   */
  SetSensorRefreshRate,

  GetRefreshRate, // Reads the current sensor refresh rate (samples per second (Hz))

  SetSlidingWindowSize, // Sets the sliding window size (how many elements are used to smooth the read data)
  GetSlidingWindowSize, // Sets the sliding window size (how many elements are used to smooth the read data)

  EnableSmoothing, // Sets whether we should use smoothing (sliding window) or not.

  //###################################### Auto Logging mode #####################################

  GetLoggingRate, // Reads the current logging data rate (samples per second (Hz))

  /**
   * @brief Only relevant in auto-logging mode.
   *
   * Sets the logging data rate.
   */
  SetLoggingRate,

  //###################################### Server mode #####################################

  /**
   * @brief Gets a single data point of corrected temperatures for both sensors.
   *
   * This request can be further refined by using request parameters.
   * - Timestamp parameter:
   *   -> the MCU will look into its RingBuffer and find the closest available sample in memory.
   *   If the given timestamp is too far off, a default value will be returned.
   * - Sample index parameter:
   *   -> the MCU will look up a given sample index in the collection and return the closest item if no direct match is found.
   *   Same as above, if the difference in sample index is too big compared to what is still in memory, a default value can be returned.
   * - Relative sample parameter (+ ref point oldest/newest ):
   *   -> Picks the nth sample, starting from the most recent one in the ring buffer or from the oldest one.
   *
   * @note This request is only available in the ServerMode.
   *
   */
  GetTemperaturesSingleSample,

  /**
   * @brief Retrieves a collection of data samples from the internal ring buffer,
   */
  GetTemperaturesRange,

  SetRtcTime,  // Sets the onboard RTC clock time (needs to be done whenever the device starts)
  ClearMemory, // Discards all currently stored memory
};




#endif // COMMAND_HEADER