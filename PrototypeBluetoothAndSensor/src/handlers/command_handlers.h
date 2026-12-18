#ifndef COMMAND_HANDLERS_HEADER
#define COMMAND_HANDLERS_HEADER

#ifdef __cplusplus
extern "C" {
#endif

#include "protocol/command_dispatcher.h"

/**
 * @brief Application-layer command handlers.
 * Each handler is pre-wired to the application modules it needs (typed accessors such as
 * config_get(), ring buffer API, ...): the dispatcher routes requests to them and carries
 * no dependency. They never touch the transport or the wire format.
 * Implemented in C++ (application types), C linkage (handler table consumed by the C
 * dispatcher).
 */

/**
 * @brief Static mapping of the implemented handlers, indexed by the command_t enum value.
 * The dispatcher references it but neither declares nor implements it.
 *
 * A command without an entry is a known-but-unimplemented command (the dispatcher answers NOT_IMPLEMENTED).
 * No runtime registration: the firmware command set is fixed at link time, and this const table lives in flash, not in RAM.
 */
extern const command_handler_fn_t command_handler_table[CMD_UNKNOWN];

/**
 * @brief CMD_SET_MODE handler: switches the working mode (auto-logging or client/server).
 * Args grammar: auto | server — the OK payload echoes the applied mode token.
 * Applies the mode through the config module accessor (config_get()).

 * @note MUST terminate any active paginated session (protocol doc): no session subsystem yet, nothing to kill so far.

 * @param[in]   request             : input request buffer (split in place and decoded)
 * @param[out]  payload             : output payload buffer, will be filled in the response if buffer size is big enough
 * @param[in]   payload_capacity    : total payload buffer capacity
 * @param[out]  payload_length      : output payload actual length
 * @return
 *  CMD_ERR_OK or
 *  CMD_ERR_BAD_ARGS on unknown mode token
 */
command_error_t cmd_set_mode(const command_message_t* request, char* payload, uint16_t payload_capacity, uint16_t* payload_length);

/**
 * @brief CMD_GET_INFO handler: answers the device protocol/firmware/hardware identity.
 * Returned payload grammar: PROT=<n>,FW=<version>,HW=<name>
 *
 * @param[in]   request             : input request buffer (split in place and decoded)
 * @param[out]  payload             : output payload buffer, will be filled in the response if buffer size is big enough
 * @param[in]   payload_capacity    : total payload buffer capacity
 * @param[out]  payload_length      : output payload actual length
 *
 * @return
 *  CMD_ERR_OK or
 *  CMD_ERR_BAD_ARGS on unknown mode token
 * @return CMD_ERR_OK
 */
command_error_t cmd_get_info(const command_message_t* request, char* payload, uint16_t payload_capacity, uint16_t* payload_length);

/**
 * @brief CMD_GET_STATUS handler: Retrieves device status (current mode, polling rate, filter modes)
 * @note This is a single shot commands. If a paginated session is opened, this command will return an error.
 *
 * @param[in]   request             : input request buffer (split in place and decoded)
 * @param[out]  payload             : output payload buffer, will be filled in the response if buffer size is big enough
 * @param[in]   payload_capacity    : total payload buffer capacity
 * @param[out]  payload_length      : output payload actual length
 * @return command_error_t
 */
command_error_t cmd_get_status(const command_message_t* request, char* payload, uint16_t payload_capacity, uint16_t* payload_length);

/**
 * @brief CMD_IS_PAGINATED_SESSION handler: Checks whether a paginated session is currently active or not.
 * @note this is one of the few single shot commands that can be sent while a paginated session is active.
 *
 * @param[in]   request             : input request buffer (split in place and decoded)
 * @param[out]  payload             : output payload buffer, will be filled in the response if buffer size is big enough
 * @param[in]   payload_capacity    : total payload buffer capacity
 * @param[out]  payload_length      : output payload actual length
 * @return command_error_t
 */
command_error_t cmd_is_paginated_session(const command_message_t* request, char* payload, uint16_t payload_capacity, uint16_t* payload_length);

/**
 * @brief CMD_CANCEL_PAGINATED_SESSION handler: Cancels a currently opened paginated session and clears associated buffers.
 * @note this is one of the few single shot commands that can be sent while a paginated session is active.
 *
 * @param[in]   request             : input request buffer (split in place and decoded)
 * @param[out]  payload             : output payload buffer, will be filled in the response if buffer size is big enough
 * @param[in]   payload_capacity    : total payload buffer capacity
 * @param[out]  payload_length      : output payload actual length
 * @return command_error_t
 */
command_error_t cmd_is_paginated_session(const command_message_t* request, char* payload, uint16_t payload_capacity, uint16_t* payload_length);

/**
 * @brief CMD_GET_TEMP handler: Retrieves the current temperature sample (for the 2 probes)
 * It'll return a payload with this grammar:
 * ```
 * "TEMP1=<a>,TEMP2=<b>,TIMESTAMP=<c>"  // TIMESTAMP here is optional and expressed in milliseconds since startup
 * ```
 *
 * @note This is a single shot commands. If a paginated session is opened, this command will return an error.
 *
 * @param[in]   request             : input request buffer (split in place and decoded)
 * @param[out]  payload             : output payload buffer, will be filled in the response if buffer size is big enough
 * @param[in]   payload_capacity    : total payload buffer capacity
 * @param[out]  payload_length      : output payload actual length
 * @return command_error_t
 */
command_error_t cmd_get_temp(const command_message_t* request, char* payload, uint16_t payload_capacity, uint16_t* payload_length);

/**
 * @brief CMD_GET_TEMP_UNCALIBRATED handler: Retrieves the (raw) current uncalibrated, uncorrected and unfiltered temperature sample (for the 2 probes)
 * It'll return a payload with this grammar:
 * ```
 * "TUNCAL1=<a>,TUNCAL2=<b>,TIMESTAMP=<c>"  // TIMESTAMP here is optional and expressed in milliseconds since startup
 * ```
 * @note This is a single shot commands. If a paginated session is opened, this command will return an error.
 *
 * @param[in]   request             : input request buffer (split in place and decoded)
 * @param[out]  payload             : output payload buffer, will be filled in the response if buffer size is big enough
 * @param[in]   payload_capacity    : total payload buffer capacity
 * @param[out]  payload_length      : output payload actual length
 * @return command_error_t
 */
command_error_t cmd_get_temp_uncalibrated(const command_message_t* request, char* payload, uint16_t payload_capacity, uint16_t* payload_length);

/**
 * @brief CMD_SET_CURRENT_TEMPERATURE handler: Sets the current temperature (in Celsius) for connected sensors.
 * This is used as part of the calibration process and the temperature is applied to all sensors, it is meant to be a steady-state external temperature reading.
 *
 * @note This is a single shot commands. If a paginated session is opened, this command will return an error.
 *
 * @param[in]   request             : input request buffer (split in place and decoded)
 * @param[out]  payload             : output payload buffer, will be filled in the response if buffer size is big enough
 * @param[in]   payload_capacity    : total payload buffer capacity
 * @param[out]  payload_length      : output payload actual length
 * @return command_error_t
 */
command_error_t cmd_set_current_temperature(const command_message_t* request, char* payload, uint16_t payload_capacity, uint16_t* payload_length);

/**
 * @brief CMD_SET_SENSOR_REFRESH_RATE handler: Sets the current probes refresh rate.
 *
 * Request format:
 * ```
 * "CMD|SET_SENSOR_REFRESH_RATE|<SEQ>|4Hz" // applies 4Hz for both sensors
 * ```
 *
 * Note: below are advanced requests that we can decode, they may be fully implemented
 * after the ALL sensor version since they bring more complexity with different sampling
 * rates on the application layer:
 * ```
 * For the first sensor: "CMD|SET_SENSOR_REFRESH_RATE|<SEQ>|TEMP1=4Hz"
 * For the second sensor: "CMD|SET_SENSOR_REFRESH_RATE|<SEQ>|TEMP2=4Hz"
 * For both, different refresh rates: "CMD|SET_SENSOR_REFRESH_RATE|<SEQ>|TEMP1=4Hz,TEMP2=2Hz"
 * ```
 *
 * Valid refresh rates are: `[4HZ, 2HZ, 1HZ, 5S, 10S, 20S, 30S, 50S]` ; borrowed from the `refresh_rates_t` enum.
 *
 * @note this is a single shot command. If a paginated session is opened, this command will return an error.
 *
 * @param[in]   request             : input request buffer (split in place and decoded)
 * @param[out]  payload             : output payload buffer, will be filled in the response if buffer size is big enough
 * @param[in]   payload_capacity    : total payload buffer capacity
 * @param[out]  payload_length      : output payload actual length
 * @return command_error_t
 */
command_error_t cmd_set_sensors_refresh_rate(const command_message_t* request, char* payload, uint16_t payload_capacity, uint16_t* payload_length);

/**
 * @brief CMD_GET_SENSOR_REFRESH_RATE handler: Retrieves the current probes refresh rate.
 *
 * Returned refresh rates are: [4HZ, 2HZ, 1HZ, 5S, 10S, 20S, 30S, 50S] ; borrowed from the refresh_rates_t enum.
 *
 * ### Response Grammar
 * ```
 * "REFRESH_RATE|TEMP1=<a>,TEMP2=<b>" Where a and b are the refresh rates for sensor 1 and 2 respectively
 * Example:
 *    "REFRESH_RATE|TEMP1=4Hz,TEMP2=2Hz"
 * ```
 *
 * @note This is a single shot commands. If a paginated session is opened, this command will return an error.
 *
 * @param[in]   request             : input request buffer (split in place and decoded)
 * @param[out]  payload             : output payload buffer, will be filled in the response if buffer size is big enough
 * @param[in]   payload_capacity    : total payload buffer capacity
 * @param[out]  payload_length      : output payload actual length
 * @return command_error_t
 */
command_error_t cmd_get_sensors_refresh_rate(const command_message_t* request, char* payload, uint16_t payload_capacity, uint16_t* payload_length);

/**
 * @brief CMD_SET_SLIDING_WINDOW_SIZE handler: sets the sliding window sample size (for both sensors)
 *
 * Request format:
 * ```
 * "CMD|SET_SLIDING_WINDOW_SIZE|<SEQ>|5" // applies 5 samples for both sensors
 * ```
 *
 * ### Advanced requests
 * ```
 * Target a specific sensor : "CMD|SET_SLIDING_WINDOW_SIZE|<SEQ>|TEMPX=5"          // applies 5 samples for the temperature "X" sensor
 * Target multiple sensors  : "CMD|SET_SLIDING_WINDOW_SIZE|<SEQ>|TEMP1=5,TEMP2=10" // applies 5 samples for sensor 1 and 10 for sensor 2
 * ```
 *
 * ### Response:
 * ```
 * "OK|SET_SLIDING_WINDOW_SIZE"
 * ```
 *
 * @note This is a single shot commands. If a paginated session is opened, this command will return an error.
 *
 * @param[in]   request             : input request buffer (split in place and decoded)
 * @param[out]  payload             : output payload buffer, will be filled in the response if buffer size is big enough
 * @param[in]   payload_capacity    : total payload buffer capacity
 * @param[out]  payload_length      : output payload actual length
 * @return command_error_t
 */
command_error_t cmd_set_sensors_sliding_window_size(const command_message_t* request, char* payload, uint16_t payload_capacity, uint16_t* payload_length);

/**
 * @brief CMD_GET_SLIDING_WINDOW_SIZE handler: fetches the sliding window sample size (for both sensors)
 * ### Response grammar
 * ```
 *  "TEMP1=<a>,TEMP2=<b>"
 * ```
 *
 * @note This is a single shot commands. If a paginated session is opened, this command will return an error.
 *
 * @param[in]   request             : input request buffer (split in place and decoded)
 * @param[out]  payload             : output payload buffer, will be filled in the response if buffer size is big enough
 * @param[in]   payload_capacity    : total payload buffer capacity
 * @param[out]  payload_length      : output payload actual length
 * @return command_error_t
 */
command_error_t cmd_get_sensors_sliding_window_size(const command_message_t* request, char* payload, uint16_t payload_capacity, uint16_t* payload_length);

/**
 * @brief CMD_SET_SMOOTHING handler: enables or disables smoothing for the sensors
 * ### Request format
 * ```
 * "CMD|SET_SMOOTHING|<SEQ>|1"                   // Sets smoothing for both sensors at once
 * "CMD|SET_SMOOTHING|<SEQ>|TEMP1=<a>"           // Sets smoothing individually for a single sensor
 * "CMD|SET_SMOOTHING|<SEQ>|TEMP1=<a>,TEMP2=<b>" // Sets smoothing for the 2 sensors in a single shot ; useful when smoothing parameters are different
 * Where a, b are either 0 (disable) or 1 (enable)
 * ```
 *
 * @note This is a single shot commands. If a paginated session is opened, this command will return an error.
 *
 * @param[in]   request             : input request buffer (split in place and decoded)
 * @param[out]  payload             : output payload buffer, will be filled in the response if buffer size is big enough
 * @param[in]   payload_capacity    : total payload buffer capacity
 * @param[out]  payload_length      : output payload actual length
 * @return command_error_t
 */
command_error_t cmd_set_smoothing(const command_message_t* request, char* payload, uint16_t payload_capacity, uint16_t* payload_length);

/**
 * @brief CMD_GET_SMOOTHING handler: enables or disables smoothing for the sensors
 * ### Request format
 * ```
 * "CMD|GET_SMOOTHING|<SEQ>"                     // Gets smoothing configuration for both sensors
 * "CMD|GET_SMOOTHING|<SEQ>|TEMPX"               // Gets smoothing configuration for a single sensor (X)
 * ```
 *
 *  ### Response grammar
 * ```
 *  "TEMP1=<a>,TEMP2=<b>"  // When both sensors are queried
 *  "TEMPX=<a>"            // When a single sensor is queried
 * ```
 *
 * @note This is a single shot commands. If a paginated session is opened, this command will return an error.
 *
 * @param[in]   request             : input request buffer (split in place and decoded)
 * @param[out]  payload             : output payload buffer, will be filled in the response if buffer size is big enough
 * @param[in]   payload_capacity    : total payload buffer capacity
 * @param[out]  payload_length      : output payload actual length
 * @return command_error_t
 */
command_error_t cmd_get_smoothing(const command_message_t* request, char* payload, uint16_t payload_capacity, uint16_t* payload_length);


#ifdef __cplusplus
}
#endif

#endif // COMMAND_HANDLERS_HEADER
