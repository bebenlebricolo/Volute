#ifndef COMMAND_HANDLERS_HEADER
#define COMMAND_HANDLERS_HEADER

#ifdef __cplusplus
extern "C" {
#endif

#include "app_context.h"
#include "protocol/command_dispatcher.h"

/**
 * @brief Application-layer command handlers.
 * Each handler is pre-wired to the application modules it needs (typed accessors such as
 * config_get(), ring buffer API, ...): the dispatcher routes requests to them and carries
 * no dependency. They never touch the transport or the wire format.
 * Pure C, like the application modules they are pre-wired to (the config module today;
 * ring buffer / session / RTC through pure-C accessors once those land): the handler
 * table is consumed by the C dispatcher through C linkage.
 *
 * Wire rules (see the protocol doc): frame type and command names are matched strictly
 * (case-sensitive); argument/payload tokens are compared case-insensitively. Responses
 * always use the canonical uppercase form.
 * Response grammars below show full OK frames.
 * SET/CANCEL commands answer `OK|<NAME>|<SEQ>` with an empty payload, except when echoing an applied/normalized
 * value (e.g. CMD_SET_MODE).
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
 * @brief consumes an application context, used by the command handlers to access
 * shared data.
 * This includes the central ring buffer and the global application configuration (for now).
 */
bool command_handlers_init(app_context_t * const app_context);

/**
 * @brief CMD_SET_MODE handler: switches the working mode (auto-logging or client/server).
 * Applies the mode through the config module accessor (config_get()).
 *
 * ### Request format
 * ```
 * "CMD|SET_MODE|<SEQ>|AUTO"    // auto-logging mode
 * "CMD|SET_MODE|<SEQ>|SERVER"  // client/server mode
 * ```
 *
 * ### Response grammar
 * ```
 * "OK|SET_MODE|<SEQ>|AUTO"    // the OK payload echoes the applied mode token
 * "OK|SET_MODE|<SEQ>|SERVER"
 * ```
 *
 * @note MUST terminate any active paginated session (protocol doc): no session subsystem yet, nothing to kill so far.
 *
 * @param[in]   request             : input request buffer (split in place and decoded)
 * @param[out]  payload             : output payload buffer, will be filled in the response if buffer size is big enough
 * @param[in]   payload_capacity    : total payload buffer capacity
 * @param[out]  payload_length      : output payload actual length
 * @return command_error_t: CMD_ERR_OK, or CMD_ERR_BAD_ARGS on unknown mode token
 */
command_error_t cmd_set_mode(const command_message_t* request, char* payload, uint16_t payload_capacity, uint16_t* payload_length);

/**
 * @brief CMD_GET_INFO handler: answers the device protocol/firmware/hardware identity.
 *
 * ### Request format
 * ```
 * "CMD|GET_INFO|<SEQ>"
 * ```
 *
 * ### Response grammar
 * ```
 * "OK|GET_INFO|<SEQ>|PROT=<n>,FW=<version>,HW=<name>"
 * Example: "OK|GET_INFO|<SEQ>|PROT=1,FW=0.1.0,HW=PICO"
 * ```
 *
 * @param[in]   request             : input request buffer (split in place and decoded)
 * @param[out]  payload             : output payload buffer, will be filled in the response if buffer size is big enough
 * @param[in]   payload_capacity    : total payload buffer capacity
 * @param[out]  payload_length      : output payload actual length
 * @return command_error_t: CMD_ERR_OK
 */
command_error_t cmd_get_info(const command_message_t* request, char* payload, uint16_t payload_capacity, uint16_t* payload_length);

/**
 * @brief CMD_GET_STATUS handler: retrieves device status (current mode, polling rate, filter modes).
 *
 * ### Request format
 * ```
 * "CMD|GET_STATUS|<SEQ>"
 * ```
 *
 * ### Response grammar
 * Flat key=value payload (no nested structures: ',' is the field separator):
 * ```
 * "OK|GET_STATUS|<SEQ>|MODE=<AUTO|SERVER>,TEMP1_RATE=<rate>,TEMP2_RATE=<rate>,TEMP1_WINDOW=<n>,TEMP2_WINDOW=<n>,TEMP1_SMOOTH=<0|1>,TEMP2_SMOOTH=<0|1>"
 *
 * Example:
 *  "OK|GET_STATUS|<SEQ>|MODE=AUTO,TEMP1_RATE=4HZ,TEMP2_RATE=4HZ,TEMP1_WINDOW=5,TEMP2_WINDOW=5,TEMP1_SMOOTH=1,TEMP2_SMOOTH=0"
 * ```
 *
 * @note This is a single-shot command: if a paginated session is opened, this command will return an error.
 *
 * @param[in]   request             : input request buffer (split in place and decoded)
 * @param[out]  payload             : output payload buffer, will be filled in the response if buffer size is big enough
 * @param[in]   payload_capacity    : total payload buffer capacity
 * @param[out]  payload_length      : output payload actual length
 * @return command_error_t
 */
command_error_t cmd_get_status(const command_message_t* request, char* payload, uint16_t payload_capacity, uint16_t* payload_length);

/**
 * @brief CMD_IS_PAGINATED_SESSION handler: checks whether a paginated session is currently active or not.
 *
 * ### Request format
 * ```
 * "CMD|IS_PAGINATED_SESSION|<SEQ>"
 * ```
 *
 * ### Response grammar
 * ```
 * "OK|IS_PAGINATED_SESSION|<SEQ>|PAGINATED"  // a paginated session is currently active
 * "OK|IS_PAGINATED_SESSION|<SEQ>|NORMAL"     // normal session, no pagination used
 * ```
 *
 * @note One of the few single-shot commands that can be sent while a paginated session is active.
 *
 * @param[in]   request             : input request buffer (split in place and decoded)
 * @param[out]  payload             : output payload buffer, will be filled in the response if buffer size is big enough
 * @param[in]   payload_capacity    : total payload buffer capacity
 * @param[out]  payload_length      : output payload actual length
 * @return command_error_t
 */
command_error_t cmd_is_paginated_session(const command_message_t* request, char* payload, uint16_t payload_capacity, uint16_t* payload_length);

/**
 * @brief CMD_CANCEL_PAGINATED_SESSION handler: cancels a currently opened paginated session and clears associated buffers.
 *
 * ### Request format
 * ```
 * "CMD|CANCEL_PAGINATED_SESSION|<SEQ>"
 * ```
 *
 * ### Response grammar
 * ```
 * "OK|CANCEL_PAGINATED_SESSION|<SEQ>"  // empty payload
 * ```
 *
 * @note One of the few single-shot commands that can be sent while a paginated session is active.
 *
 * @param[in]   request             : input request buffer (split in place and decoded)
 * @param[out]  payload             : output payload buffer, will be filled in the response if buffer size is big enough
 * @param[in]   payload_capacity    : total payload buffer capacity
 * @param[out]  payload_length      : output payload actual length
 * @return command_error_t
 */
command_error_t cmd_cancel_paginated_session(const command_message_t* request, char* payload, uint16_t payload_capacity, uint16_t* payload_length);

/**
 * @brief CMD_GET_TEMP handler: retrieves the current temperature sample (for the 2 probes).
 *
 * ### Request format
 * ```
 * "CMD|GET_TEMP|<SEQ>"
 * ```
 *
 * ### Response grammar
 * ```
 * "OK|GET_TEMP|<SEQ>|TEMP1=<a>,TEMP2=<b>,TIMESTAMP=<c>"  // TIMESTAMP here is optional and expressed in milliseconds since startup
 * ```
 *
 * @note This is a single-shot command: if a paginated session is opened, this command will return an error.
 *
 * @param[in]   request             : input request buffer (split in place and decoded)
 * @param[out]  payload             : output payload buffer, will be filled in the response if buffer size is big enough
 * @param[in]   payload_capacity    : total payload buffer capacity
 * @param[out]  payload_length      : output payload actual length
 * @return command_error_t
 */
command_error_t cmd_get_temp(const command_message_t* request, char* payload, uint16_t payload_capacity, uint16_t* payload_length);

/**
 * @brief CMD_GET_TEMP_UNCALIBRATED handler: retrieves the latest available uncalibrated, uncorrected and unfiltered temperature sample (for the 2 probes).
 *
 * ### Request format
 * ```
 * "CMD|GET_TEMP_UNCALIBRATED|<SEQ>"
 * ```
 *
 * ### Response grammar
 * ```
 * "OK|GET_TEMP_UNCALIBRATED|<SEQ>|TUNCAL1=<a>,TUNCAL2=<b>,TIMESTAMP=<c>"  // TIMESTAMP here is optional and expressed in milliseconds since startup
 * ```
 *
 * @note This is a single-shot command: if a paginated session is opened, this command will return an error.
 *
 * @param[in]   request             : input request buffer (split in place and decoded)
 * @param[out]  payload             : output payload buffer, will be filled in the response if buffer size is big enough
 * @param[in]   payload_capacity    : total payload buffer capacity
 * @param[out]  payload_length      : output payload actual length
 * @return command_error_t
 */
command_error_t cmd_get_temp_uncalibrated(const command_message_t* request, char* payload, uint16_t payload_capacity, uint16_t* payload_length);

/**
 * @brief CMD_SET_CURRENT_TEMPERATURE handler: sets the current temperature (in Celsius) for connected sensors.
 * This is used as part of the calibration process and the temperature is applied to all sensors, it is meant to be a steady-state external temperature reading.
 *
 * ### Request format
 * ```
 * // Note: only ONE decimal place is supported, the smaller digits are plainly ignored
 * "CMD|SET_CURRENT_TEMPERATURE|<SEQ>|<temp_celsius>"  // e.g. "CMD|SET_CURRENT_TEMPERATURE|<SEQ>|23.5"
 * ```
 *
 * ### Response grammar
 * ```
 * "OK|SET_CURRENT_TEMPERATURE|<SEQ>"  // empty payload
 * ```
 *
 * @note This is a single-shot command: if a paginated session is opened, this command will return an error.
 *
 * @param[in]   request             : input request buffer (split in place and decoded)
 * @param[out]  payload             : output payload buffer, will be filled in the response if buffer size is big enough
 * @param[in]   payload_capacity    : total payload buffer capacity
 * @param[out]  payload_length      : output payload actual length
 * @return command_error_t
 */
command_error_t cmd_set_current_temperature(const command_message_t* request, char* payload, uint16_t payload_capacity, uint16_t* payload_length);

/**
 * @brief CMD_SET_SENSOR_REFRESH_RATE handler: sets the current probes refresh rate.
 *
 * ### Request format
 * ```
 * "CMD|SET_SENSOR_REFRESH_RATE|<SEQ>|4HZ" // applies 4HZ for both sensors
 * ```
 *
 * ### Advanced requests
 * Below are advanced requests that we can decode, they may be fully implemented
 * after the ALL sensor version since they bring more complexity with different sampling
 * rates on the application layer:
 * ```
 * For the first sensor: "CMD|SET_SENSOR_REFRESH_RATE|<SEQ>|TEMP1=4HZ"
 * For the second sensor: "CMD|SET_SENSOR_REFRESH_RATE|<SEQ>|TEMP2=4HZ"
 * For both, different refresh rates: "CMD|SET_SENSOR_REFRESH_RATE|<SEQ>|TEMP1=4HZ,TEMP2=2HZ"
 * ```
 *
 * Valid refresh rates are: `[4HZ, 2HZ, 1HZ, 5S, 10S, 20S, 30S, 60S]` ; borrowed from the `refresh_rates_t` enum.
 *
 * ### Response grammar
 * ```
 * "OK|SET_SENSOR_REFRESH_RATE|<SEQ>"  // empty payload
 * ```
 *
 * @note This is a single-shot command: if a paginated session is opened, this command will return an error.
 *
 * @param[in]   request             : input request buffer (split in place and decoded)
 * @param[out]  payload             : output payload buffer, will be filled in the response if buffer size is big enough
 * @param[in]   payload_capacity    : total payload buffer capacity
 * @param[out]  payload_length      : output payload actual length
 * @return command_error_t
 */
command_error_t cmd_set_sensors_refresh_rate(const command_message_t* request, char* payload, uint16_t payload_capacity, uint16_t* payload_length);

/**
 * @brief CMD_GET_SENSOR_REFRESH_RATE handler: retrieves the current probes refresh rate.
 *
 * ### Request format
 * ```
 * "CMD|GET_SENSOR_REFRESH_RATE|<SEQ>"
 * ```
 *
 * Returned refresh rates are: [4HZ, 2HZ, 1HZ, 5S, 10S, 20S, 30S, 60S] ; borrowed from the refresh_rates_t enum.
 *
 * ### Response grammar
 * ```
 * "OK|GET_SENSOR_REFRESH_RATE|<SEQ>|RATE_TEMP1=<a>,RATE_TEMP2=<b>"  // a and b are the refresh rates for sensor 1 and 2 respectively
 * Example: "OK|GET_SENSOR_REFRESH_RATE|<SEQ>|RATE_TEMP1=4HZ,RATE_TEMP2=2HZ"
 * ```
 *
 * @note This is a single-shot command: if a paginated session is opened, this command will return an error.
 *
 * @param[in]   request             : input request buffer (split in place and decoded)
 * @param[out]  payload             : output payload buffer, will be filled in the response if buffer size is big enough
 * @param[in]   payload_capacity    : total payload buffer capacity
 * @param[out]  payload_length      : output payload actual length
 * @return command_error_t
 */
command_error_t cmd_get_sensors_refresh_rate(const command_message_t* request, char* payload, uint16_t payload_capacity, uint16_t* payload_length);

/**
 * @brief CMD_SET_SLIDING_WINDOW_SIZE handler: sets the sliding window sample size (for both sensors).
 *
 * ### Request format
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
 * ### Response grammar
 * ```
 * "OK|SET_SLIDING_WINDOW_SIZE|<SEQ>"  // empty payload
 * ```
 *
 * @note This is a single-shot command: if a paginated session is opened, this command will return an error.
 *
 * @param[in]   request             : input request buffer (split in place and decoded)
 * @param[out]  payload             : output payload buffer, will be filled in the response if buffer size is big enough
 * @param[in]   payload_capacity    : total payload buffer capacity
 * @param[out]  payload_length      : output payload actual length
 * @return command_error_t
 */
command_error_t cmd_set_sensors_sliding_window_size(const command_message_t* request, char* payload, uint16_t payload_capacity, uint16_t* payload_length);

/**
 * @brief CMD_GET_SLIDING_WINDOW_SIZE handler: fetches the sliding window sample size (for both sensors).
 *
 * ### Request format
 * ```
 * "CMD|GET_SLIDING_WINDOW_SIZE|<SEQ>"
 * ```
 *
 * ### Response grammar
 * ```
 * "OK|GET_SLIDING_WINDOW_SIZE|<SEQ>|TEMP1=<a>,TEMP2=<b>"
 * ```
 *
 * @note This is a single-shot command: if a paginated session is opened, this command will return an error.
 *
 * @param[in]   request             : input request buffer (split in place and decoded)
 * @param[out]  payload             : output payload buffer, will be filled in the response if buffer size is big enough
 * @param[in]   payload_capacity    : total payload buffer capacity
 * @param[out]  payload_length      : output payload actual length
 * @return command_error_t
 */
command_error_t cmd_get_sensors_sliding_window_size(const command_message_t* request, char* payload, uint16_t payload_capacity, uint16_t* payload_length);

/**
 * @brief CMD_SET_SMOOTHING handler: enables or disables smoothing for the sensors.
 *
 * ### Request format
 * ```
 * "CMD|SET_SMOOTHING|<SEQ>|1"                   // Sets smoothing for both sensors at once
 * "CMD|SET_SMOOTHING|<SEQ>|TEMP1=<a>"           // Sets smoothing individually for a single sensor
 * "CMD|SET_SMOOTHING|<SEQ>|TEMP1=<a>,TEMP2=<b>" // Sets smoothing for the 2 sensors in a single shot ; useful when smoothing parameters are different
 * Where a, b are either 0 (disable) or 1 (enable)
 * ```
 *
 * ### Response grammar
 * ```
 * "OK|SET_SMOOTHING|<SEQ>"  // empty payload
 * ```
 *
 * @note This is a single-shot command: if a paginated session is opened, this command will return an error.
 *
 * @param[in]   request             : input request buffer (split in place and decoded)
 * @param[out]  payload             : output payload buffer, will be filled in the response if buffer size is big enough
 * @param[in]   payload_capacity    : total payload buffer capacity
 * @param[out]  payload_length      : output payload actual length
 * @return command_error_t
 */
command_error_t cmd_set_smoothing(const command_message_t* request, char* payload, uint16_t payload_capacity, uint16_t* payload_length);

/**
 * @brief CMD_GET_SMOOTHING handler: retrieves the smoothing configuration of the sensors.
 *
 * ### Request format
 * ```
 * "CMD|GET_SMOOTHING|<SEQ>"                     // Gets smoothing configuration for both sensors
 * "CMD|GET_SMOOTHING|<SEQ>|TEMPX"               // Gets smoothing configuration for a single sensor (X)
 * ```
 *
 * ### Response grammar
 * ```
 * "OK|GET_SMOOTHING|<SEQ>|TEMP1=<a>,TEMP2=<b>"  // When both sensors are queried
 * "OK|GET_SMOOTHING|<SEQ>|TEMPX=<a>"            // When a single sensor is queried
 * ```
 *
 * @note This is a single-shot command: if a paginated session is opened, this command will return an error.
 *
 * @param[in]   request             : input request buffer (split in place and decoded)
 * @param[out]  payload             : output payload buffer, will be filled in the response if buffer size is big enough
 * @param[in]   payload_capacity    : total payload buffer capacity
 * @param[out]  payload_length      : output payload actual length
 * @return command_error_t
 */
command_error_t cmd_get_smoothing(const command_message_t* request, char* payload, uint16_t payload_capacity, uint16_t* payload_length);

// ###################################### Auto-logging mode commands ######################################

/**
 * @brief CMD_GET_LOGGING_RATE handler: retrieves the current logging data rate (auto-logging mode only).
 *
 * ### Request format
 * ```
 * "CMD|GET_LOGGING_RATE|<SEQ>"
 * ```
 *
 * ### Response grammar
 * ```
 * "OK|GET_LOGGING_RATE|<SEQ>|RATE=<rate>"
 * Example: "OK|GET_LOGGING_RATE|<SEQ>|RATE=1HZ"
 * ```
 *
 * @note This is a single-shot command: if a paginated session is opened, this command will return an error.
 *
 * @param[in]   request             : input request buffer (split in place and decoded)
 * @param[out]  payload             : output payload buffer, will be filled in the response if buffer size is big enough
 * @param[in]   payload_capacity    : total payload buffer capacity
 * @param[out]  payload_length      : output payload actual length
 * @return command_error_t: CMD_ERR_OK, or CMD_ERR_BAD_STATE outside auto-logging mode
 */
command_error_t cmd_get_logging_rate(const command_message_t* request, char* payload, uint16_t payload_capacity, uint16_t* payload_length);

/**
 * @brief CMD_SET_LOGGING_RATE handler: sets the logging data rate (auto-logging mode only).
 *
 * ### Request format
 * ```
 * "CMD|SET_LOGGING_RATE|<SEQ>|<rate>"  // rate token, e.g. "CMD|SET_LOGGING_RATE|<SEQ>|1HZ"
 * ```
 *
 * ### Response grammar
 * ```
 * "OK|SET_LOGGING_RATE|<SEQ>"  // empty payload
 * ```
 *
 * @note This is a single-shot command: if a paginated session is opened, this command will return an error.
 *
 * @param[in]   request             : input request buffer (split in place and decoded)
 * @param[out]  payload             : output payload buffer, will be filled in the response if buffer size is big enough
 * @param[in]   payload_capacity    : total payload buffer capacity
 * @param[out]  payload_length      : output payload actual length
 * @return command_error_t: CMD_ERR_OK, CMD_ERR_BAD_ARGS on unknown rate token, or CMD_ERR_BAD_STATE outside auto-logging mode
 */
command_error_t cmd_set_logging_rate(const command_message_t* request, char* payload, uint16_t payload_capacity, uint16_t* payload_length);

// ###################################### Server mode commands ######################################

/**
 * @brief CMD_GET_TEMPERATURES_SINGLE_SAMPLE handler: retrieves a single temperature sample from the ring buffer (server mode only).
 *
 * ### Request format
 * ```
 * "CMD|GET_TEMPERATURES_SINGLE_SAMPLE|<SEQ>"                      // latest sample
 * "CMD|GET_TEMPERATURES_SINGLE_SAMPLE|<SEQ>|TS=<t>"               // closest sample to timestamp t (1/4 s units)
 * "CMD|GET_TEMPERATURES_SINGLE_SAMPLE|<SEQ>|IDX=<n>"              // closest sample to index n
 * "CMD|GET_TEMPERATURES_SINGLE_SAMPLE|<SEQ>|REF=OLDEST,N=<count>" // nth sample from the oldest in memory
 * "CMD|GET_TEMPERATURES_SINGLE_SAMPLE|<SEQ>|REF=NEWEST,N=<count>" // nth sample from the most recent
 * ```
 * If the requested sample/timestamp is too far outside what the memory holds, CMD_ERR_NOT_FOUND is returned.
 *
 * ### Response grammar
 * One CSV sample row (index, timestamp, then corrected/unfiltered temperatures for both probes):
 * ```
 * "OK|GET_TEMPERATURES_SINGLE_SAMPLE|<SEQ>|<index>,<timestamp>,<p1_corrected>,<p1_unfiltered>,<p2_corrected>,<p2_unfiltered>"
 * ```
 *
 * @note This is a single-shot command: if a paginated session is opened, this command will return an error.
 *
 * @param[in]   request             : input request buffer (split in place and decoded)
 * @param[out]  payload             : output payload buffer, will be filled in the response if buffer size is big enough
 * @param[in]   payload_capacity    : total payload buffer capacity
 * @param[out]  payload_length      : output payload actual length
 * @return command_error_t: CMD_ERR_OK, CMD_ERR_BAD_ARGS on malformed addressing, CMD_ERR_NOT_FOUND if out of memory range, or CMD_ERR_BAD_STATE outside server mode
 */
command_error_t cmd_get_temperatures_single_sample(const command_message_t* request, char* payload, uint16_t payload_capacity, uint16_t* payload_length);

/**
 * @brief CMD_GET_TEMPERATURES_RANGE handler: retrieves a range of temperature samples from the ring buffer (server mode only).
 * Opens a paginated session: the first page is returned immediately, the next pages are pulled by the client with NEXT|<SEQ>.
 *
 * ### Request format
 * ```
 * "CMD|GET_TEMPERATURES_RANGE|<SEQ>|<addressing args>"  // same addressing as CMD_GET_TEMPERATURES_SINGLE_SAMPLE: TS=<t> | IDX=<n> | REF=OLDEST|NEWEST,N=<count>
 * ```
 *
 * ### Response grammar
 * Each page carries its own sample bounds so the client can detect gaps/duplicates on its own; records are ';'-separated:
 * ```
 * "OK|GET_TEMPERATURES_RANGE|<SEQ>|MORE,<page_from>,<page_to>,<remaining>;<row>;<row>;..."
 * "OK|GET_TEMPERATURES_RANGE|<SEQ>|LAST,<page_from>,<page_to>,0;<row>;..."  // last page, terminates the session
 * "ERR|GET_TEMPERATURES_RANGE|<SEQ>|RANGE_LOST"                             // page overwritten by the ring buffer, session dies
 * ```
 *
 * @note This is the paginated command: while its session is open, single-shot commands return an error and a second range request returns CMD_ERR_BUSY.
 * The session dies on LAST, on RANGE_LOST, on CMD_SET_MODE, on CMD_CLEAR_MEMORY and on disconnection.
 *
 * @param[in]   request             : input request buffer (split in place and decoded)
 * @param[out]  payload             : output payload buffer, will be filled in the response if buffer size is big enough
 * @param[in]   payload_capacity    : total payload buffer capacity
 * @param[out]  payload_length      : output payload actual length
 * @return command_error_t: CMD_ERR_OK, CMD_ERR_BAD_ARGS on malformed addressing, CMD_ERR_BUSY if a session is already open, CMD_ERR_RANGE_LOST, or CMD_ERR_BAD_STATE outside server mode
 */
command_error_t cmd_get_temperatures_range(const command_message_t* request, char* payload, uint16_t payload_capacity, uint16_t* payload_length);

/**
 * @brief CMD_SET_RTC_TIME handler: sets the onboard RTC clock time (needs to be done whenever the device starts).
 *
 * ### Request format
 * ```
 * "CMD|SET_RTC_TIME|<SEQ>|<unix_epoch_s>"  // e.g. "CMD|SET_RTC_TIME|<SEQ>|1767225600"
 * ```
 *
 * ### Response grammar
 * ```
 * "OK|SET_RTC_TIME|<SEQ>"  // empty payload
 * ```
 *
 * @note This is a single-shot command: if a paginated session is opened, this command will return an error.
 *
 * @param[in]   request             : input request buffer (split in place and decoded)
 * @param[out]  payload             : output payload buffer, will be filled in the response if buffer size is big enough
 * @param[in]   payload_capacity    : total payload buffer capacity
 * @param[out]  payload_length      : output payload actual length
 * @return command_error_t: CMD_ERR_OK, or CMD_ERR_BAD_ARGS on malformed timestamp
 */
command_error_t cmd_set_rtc_time(const command_message_t* request, char* payload, uint16_t payload_capacity, uint16_t* payload_length);

/**
 * @brief CMD_CLEAR_MEMORY handler: discards all currently stored samples.
 *
 * ### Request format
 * ```
 * "CMD|CLEAR_MEMORY|<SEQ>"
 * ```
 *
 * ### Response grammar
 * ```
 * "OK|CLEAR_MEMORY|<SEQ>"  // empty payload
 * ```
 *
 * @note MUST terminate any active paginated session (like CMD_SET_MODE, protocol doc): no session subsystem yet, nothing to kill so far.
 *
 * @param[in]   request             : input request buffer (split in place and decoded)
 * @param[out]  payload             : output payload buffer, will be filled in the response if buffer size is big enough
 * @param[in]   payload_capacity    : total payload buffer capacity
 * @param[out]  payload_length      : output payload actual length
 * @return command_error_t: CMD_ERR_OK
 */
command_error_t cmd_clear_memory(const command_message_t* request, char* payload, uint16_t payload_capacity, uint16_t* payload_length);


#ifdef __cplusplus
}
#endif

#endif // COMMAND_HANDLERS_HEADER
