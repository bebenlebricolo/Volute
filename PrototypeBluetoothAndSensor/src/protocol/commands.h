#ifndef COMMAND_HEADER
#define COMMAND_HEADER

#ifdef __cplusplus
extern "C" {
#endif


/**
* @brief Provides all commands code supported by this device.
* For now, this is a single continuous enum which might be split into sub-enums later.
*/
typedef enum
{
    SetMode = 0,           // set the working mode (AutoLogging or ServerMode)

    GetStatus,             // request the current status (button state, probe connection state)

    GetInfo,  // Retrieves device info data (firmware version)

    // May conflict a little bit with the ServerMode request modes
    GetTemp,               // request the current temperature readings
    GetTempUncalibrated,   // Reads the raw temperature in Celsius before correction is applied.

    //###################################### Common commands (available in both modes) #####################################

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
    GetSlidingWindowSize, // Retrieves the sliding window size (how many elements are used to smooth the read data)

    UseSmoothing, // Sets whether we should use smoothing (sliding window) or not.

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


    COMMAND_UNKNOWN, // Used to know the last value of the command handler.

} Command_t;


/**
* @brief message type enum (used in messages exchanges between client and embedded server)
*/
typedef enum
{
    MESSAGE_TYPE_COMMAND = 0,   // This message is a REQUEST (type "command")
    MESSAGE_TYPE_NEXT,          // Used to query the next page (used for paginated requests)
    MESSAGE_TYPE_OK,            // This message is an acknowledgment/Status response (OK)
    MESSAGE_TYPE_ERROR,         // This message communicates an error status
    MESSAGE_TYPE_EVENT,         // This message communicates an event (notification that does not expect responses)
    MESSAGE_TYPE_UNKNOWN        // Unknown message kind (used as a default enum value)
} MessageType_t;


/**
* @brief Common error codes shared by all commands (encoded as text tokens in ERR frames).
* Handlers return a CommandError_t: ERR_OK means success.
* @note The common codes are stable: command-specific codes are appended after the
* ERR__COMMON_END sentinel, never inserted in between.
*/
typedef enum
{
    ERR_OK = 0,                 // No error: success marker, never encoded in an ERR frame
    ERR_BAD_ARGS,               // Malformed or out-of-range arguments
    ERR_BAD_STATE,              // Command not available in the current working mode
    ERR_RANGE_LOST,             // Paginated session data overwritten by the ring buffer
    ERR_NOT_FOUND,              // Requested sample/timestamp outside of what the memory holds
    ERR_UNKNOWN_CMD,            // Wire name not in the command table
    ERR_BUSY,                   // A previous bulk transfer is still being drained (transient, retry)
    ERR_NOT_IMPLEMENTED,        // Command is known but has no handler yet (firmware work in progress)

    ERR__COMMON_END,            // Sentinel: command-specific codes are appended after this one

    ERROR_UNKNOWN               // Unknown error code (used as a default enum value)
} CommandError_t;



#ifdef __cplusplus
}
#endif

#endif // COMMAND_HEADER