// Application-layer command handlers: pre-wired to the application modules
// (see command_handlers.h). Pure C (the application modules such as the config module
// are C too): the handler table in command_handler_table.c references them directly.

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#include "command_handlers.h"
#include "config.h"
#include "session.h"

// Used to access ring buffer related functions
#include "data/ring_buffer.h"

// ############################################################################################################
// ####################################### Macros and definitions #############################################
// ############################################################################################################

// Identity of the protocol/firmware pair (see the CMD_GET_INFO entry of the protocol doc).
// String macros carry no parentheses: they must concatenate with adjacent literals.
#define VOLUTE_PROTOCOL_VERSION "1"
#define VOLUTE_FIRMWARE_VERSION "0.1.0"
#define VOLUTE_HARDWARE_NAME "PICO"

#define TEMP_BUFF_LENGTH (16U)
#define MAX_PARSED_DIGIT_UINT (3U)     // Maximum allowed digits to be parsed
#define MAX_PARSED_MARKER_LENGTH (16U) // Maximum allowed marker length "TUNCAL1=" => 9 + 1 (\0)

#define CHECK_CONTEXT()                                                                                                                              \
    if(app_context == NULL || app_context->ring_buffer.buffer == NULL)                                                                               \
        return CMD_ERR_UNINITIALIZED;

// ############################################################################################################
// ############################### Local static functions declarations ########################################
// ############################################################################################################

/**
 * @brief Writes an empty payload (basically resets the payload length to zero and calls it a day)
 *
 * @param payload_length
 * @return command_error_t
 */
static command_error_t write_empty_payload(uint16_t* payload_length);

/**
 * @brief Formats a temperature held in tenths of a degree (the `corrected` encoding, see main.cpp
 * sample acquisition) as Celsius with two decimals, e.g. 235 -> "23.50".
 *
 * @param[out] out      : output buffer receiving the NUL-terminated string
 * @param[in]  capacity : output buffer capacity
 * @param[in]  tenths   : temperature in tenths of a degree
 */
static void format_tenths_celsius(char* const out, const uint16_t capacity, const uint16_t tenths);

/**
 * @brief Formats a raw MAX6675 sample (UQ10.2 fixed point, quarter-degrees — the `unfiltered`
 * encoding) as Celsius with two decimals, e.g. 94 -> "23.50", 93 -> "23.25".
 *
 * @param[out] out      : output buffer receiving the NUL-terminated string
 * @param[in]  capacity : output buffer capacity
 * @param[in]  raw      : raw 12-bit sample (validity MSB must be clear, checked by the caller)
 */
static void format_raw_celsius(char* const out, const uint16_t capacity, const uint16_t raw);

/**
 * @brief checks whether a string buffer contains only digit characters (no other character)
 * Note: this function will stop evaluating the buffer when reaching the end of the buffer (via the parameter size) or at the first
 * occurrence of a null character (when we overestimated the buffer length)
 *
 * @param[in] str  : subject string
 * @param[in] size : subject buffer length
 * @return true input string only has digit characters, false otherwise
 */
static bool contains_only_digits(const char* str, uint32_t size);

/**
 * @brief small helper to decode numerical payload for incoming request in the form : "<marker><parameter>"
 * E.g. "TEMP1=35" -> marker: "TEMP1=", parameter = "35\0"
 * When the parameter to be decoded exceeds the expected decoding length, when the parameter string buffer is full, or when no digit could be
 * decoded at all, this function fails (returns false). Upon failure, parameter string buffer still holds a partially decoded value and may be
 * discarded.
 *
 * @param[in] request           : input request command message (with string buffers)
 * @param[in] marker            : string marker that we should look for in the incoming request argument string (E.g. "TEMP1="). Note: marker should
 * be a null terminated string to avoid Out of bounds reads.
 * @param[out] parameter        : parameter output string buffer. Modified when parsing, should be discarded if return status is "false"
 * @param[in] param_buf_length  : parameter string buffer total capacity
 * @param[in] max_decoded_char  : restricts the amount of characters that can be decoded as "parameter". E.g. limit to 1 for binary parameters (such
 * as "TEMP1=1" for smoothing ON/OFF)
 * @param[out] decoded_count    : encodes the amount of characters actually decoded [0, max_decoded_chars]
 */
static bool extract_numerical_parameter(const command_message_t* request,
                                        const char* marker,
                                        char* parameter,
                                        uint8_t param_buf_length,
                                        uint8_t max_decoded_chars,
                                        uint8_t* const decoded_count);

/**
 * @brief Used when sanitizing input requests parameters.
 * This function allows to check than an extracted parameter string only contains valid character sets (case insensitive check, uses the UPPERCASE
 * form)
 *
 * @param[in] parameter         : input parameter string to be checked (subject)
 * @param[in] param_str_length  : input parameter string length
 * @param[in] reference_chars   : reference character set
 * @param[in] ref_char_length   : reference character set element count
 * @returns true: all characters of the input parameter string are valid ; false: at least one character is invalid
 */
static bool is_param_character_ok(const char* parameter, uint8_t param_str_length, const char* reference_chars, uint8_t ref_char_length);

/**
 * @brief central application context pointer.
 */
static app_context_t* app_context = NULL;

bool command_handlers_init(app_context_t* const p_app_context)
{
    app_context = p_app_context;
    return true;
}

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
    CHECK_CONTEXT();

    (void)payload_capacity;

    // Pre-wired dependency: the firmware configuration instance lives in the application context.
    config_t* config = &(app_context->config);

    // Args grammar: auto | server (see the protocol doc)
    const char* applied_token = NULL;
    for(uint8_t i = 0; i < MODE_UNKNOWN; i++)
    {
        if(0 == strcasecmp(request->arguments, working_modes_lookup[i]))
        {
            config->working_mode = (working_modes_t)i;
            applied_token = working_modes_lookup[i];
            break;
        }

        // Unsupported case, none of the mode values matched.
        if(i == MODE_UNKNOWN - 1)
        {
            return CMD_ERR_BAD_ARGS;
        }
    }

    // CMD_SET_MODE must terminate any active paginated transfer session (protocol doc).
    // This will likely notify client code that the session has been forcefully cleared.
    session_clear(true);

    // OK payload: the applied mode token
    const uint16_t length = (uint16_t)strlen(applied_token);
    memcpy(payload, applied_token, length);
    *payload_length = length;

    // Note: the command_dispatcher retrieves this status and delegates the OK response buffer writing to the
    // command_encoder. --> The payload here is the rightmost part of the final response !!
    return CMD_ERR_OK;
}

// ---------------------------------------------------------------------------
// Status / paginated session
// ---------------------------------------------------------------------------

command_error_t cmd_get_status(const command_message_t* request, char* payload, uint16_t payload_capacity, uint16_t* payload_length)
{
    CHECK_CONTEXT();

    // Request buffer does not need further analysis here.
    (void)request;

    // Pre-wired dependency: the firmware configuration instance lives in the application context.
    const config_t* config = &(app_context->config);

    const char* mode_token = NULL;
    if(false == working_mode_to_string(config->working_mode, &mode_token))
    {
        (void)working_mode_to_string(MODE_UNKNOWN, &mode_token);
    }

    // The config holds a single refresh rate / window size / smoothing flag shared by both
    // probes: TEMP1/TEMP2 mirror it until per-sensor config lands.
    const char* rate = NULL;
    if(false == refresh_rate_to_string(config->sensor_refresh_rate, &rate))
    {
        (void)refresh_rate_to_string(REFRESH_RATE_UNKNOWN, &rate);
    }

    const unsigned window = config->smoothing_window_size;
    const unsigned smooth = config->smoothing_enabled ? 1U : 0U;

    // Encode output payload, flat configuration string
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
        // Cannot happen: payloads are short, way below the dispatcher scratch size. Defensive only.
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

    session_clear(true); // kills the active paginated session, if any
    return write_empty_payload(payload_length);
}

// ---------------------------------------------------------------------------
// Sensor refresh rate
// ---------------------------------------------------------------------------

command_error_t cmd_set_sensors_refresh_rate(const command_message_t* request, char* payload, uint16_t payload_capacity, uint16_t* payload_length)
{
    CHECK_CONTEXT();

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

    app_context->config.sensor_refresh_rate = rate;
    return write_empty_payload(payload_length);
}

command_error_t cmd_get_sensors_refresh_rate(const command_message_t* request, char* payload, uint16_t payload_capacity, uint16_t* payload_length)
{
    CHECK_CONTEXT();

    (void)request;

    const config_t* config = &(app_context->config);
    const char* rate = NULL;
    if(false == refresh_rate_to_string(config->sensor_refresh_rate, &rate))
    {
        (void)refresh_rate_to_string(REFRESH_RATE_UNKNOWN, &rate);
    }

    // For now, both sensor share the same refresh rate.
    // TODO: Implement dual modes when configuration enables it.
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

static bool contains_only_digits(const char* str, uint32_t size)
{
    for(uint32_t i = 0; i < size; i++)
    {
        // Stops at first null character
        if(str[i] == '\0')
        {
            break;
        }

        if(false == isdigit((unsigned char)str[i]))
        {
            return false;
        }
    }
    return true;
}

command_error_t cmd_set_sensors_sliding_window_size(const command_message_t* request,
                                                    char* payload,
                                                    uint16_t payload_capacity,
                                                    uint16_t* payload_length)
{
    CHECK_CONTEXT();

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

    // Args check: digits only (no sign, no leading whitespace, like the frame SEQ parser),
    // non zero, within the sliding window capacity
    if(false == contains_only_digits(request->arguments, request->args_length) //
       || (size == 0U) || (size > SLIDING_WINDOW_BUFFER_SIZE))                 //
    {
        return CMD_ERR_BAD_ARGS;
    }

    // Resize both live windows immediately, then mirror the applied size in the config.
    uint8_t new_size = (uint8_t)size;
    bool success = sliding_window_set_max_size(&app_context->s1, new_size);
    success &= sliding_window_set_max_size(&app_context->s2, new_size);
    if(false == success)
    {
        return CMD_ERR_BAD_ARGS;
    }

    // Update the config last, when we managed to set the new size.
    app_context->config.smoothing_window_size = new_size;
    return write_empty_payload(payload_length);
}

command_error_t cmd_get_sensors_sliding_window_size(const command_message_t* request,
                                                    char* payload,
                                                    uint16_t payload_capacity,
                                                    uint16_t* payload_length)
{
    CHECK_CONTEXT();

    (void)request;

    // Read directly from sliding windows handlers
    uint8_t s1_size = app_context->s1.size;
    uint8_t s2_size = app_context->s2.size;

    const int written = snprintf(payload, payload_capacity, "TEMP1=%u,TEMP2=%u", s1_size, s2_size);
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

static bool extract_numerical_parameter(const command_message_t* request,
                                        const char* marker,
                                        char* parameter,
                                        uint8_t param_buf_length,
                                        uint8_t max_decoded_chars,
                                        uint8_t* const decoded_count)
{
    // clang-format off
    // Optional defensive check, should not happen under real world usage.
    if(NULL == request || NULL == marker || NULL == parameter
    || 0 == param_buf_length || 0 == max_decoded_chars || decoded_count == NULL)
    {
        return false;
    }
    // clang-format on

    // The parser hands over NUL-terminated argument strings (args_length == strlen(arguments)):
    // strstr is sufficient here (strnstr is a BSD extension, absent from glibc and newlib).
    char* marker_pos = strstr(request->arguments, marker);
    if(NULL == marker_pos)
    {
        return false;
    }

    uint8_t marker_length = (uint8_t)strnlen(marker, MAX_PARSED_MARKER_LENGTH);

    // TEMP1 parameter found
    char const* current = marker_pos + marker_length;
    uint8_t index = 0;
    *decoded_count = 0;

    // Parse incoming digits, up to the maximum allowed
    while(isdigit((unsigned char)*current) && index < (param_buf_length - 1))
    {
        parameter[index] = *current;
        (*decoded_count)++;
        index++;

        // Pointer on the input request argument string buffer (read-only)
        current++;
    }

    // Terminate the copied string
    parameter[index] = '\0';

    // Wrong parameters, reject the incoming request: no digit decoded at all, or too many digits
    if((index == 0U) || (index > max_decoded_chars))
    {
        return false;
    }

    return true;
}

static bool is_param_character_ok(const char* parameter, uint8_t param_str_length, const char* reference_chars, uint8_t ref_char_length)
{
    // Iterate over each one the parameter string character and validates against the reference character set
    for(uint8_t i = 0; i < param_str_length; i++)
    {
        bool match_one = false;

        for(uint8_t j = 0; j < ref_char_length; j++)
        {
            // Case insensitive check: compare all uppercase values.
            if(toupper((unsigned char)parameter[i]) == toupper((unsigned char)reference_chars[j]))
            {
                match_one = true;
                break;
            }
        }

        // Break on the first character of the parameter string that matched none of the reference characters array
        if(false == match_one)
        {
            return false;
        }
    }

    return true;
}

command_error_t cmd_set_smoothing(const command_message_t* request, char* payload, uint16_t payload_capacity, uint16_t* payload_length)
{
    CHECK_CONTEXT();

    (void)payload;
    (void)payload_capacity;

    const char allowed_characters[] = "01";
    // sizeof counts the NUL terminator: exclude it from the reference character set
    const uint8_t ref_values_count = (uint8_t)(sizeof(allowed_characters) - 1U);

    // Multi-sensor assignment form (TEMP1=<a>, TEMP2=<b>): recognized by the grammar but needs
    // per-sensor config, which does not exist yet.
    if((request->args_length != 0U) && (strchr(request->arguments, '=') != NULL))
    {
        bool smoothing_enabled = true;

        char temp1_marker[] = "TEMP1=";
        char* temp1 = strstr(request->arguments, temp1_marker);
        char temp1_param[TEMP_BUFF_LENGTH] = {0};
        uint8_t decoded_count_1 = 0;
        if(temp1 != NULL)
        {
            // clang-format off
            bool decoding_success = extract_numerical_parameter(request,
                                                                temp1_marker,
                                                                temp1_param,
                                                                TEMP_BUFF_LENGTH,
                                                                MAX_PARSED_DIGIT_UINT,
                                                                &decoded_count_1);
            // clang-format on
            if(false == decoding_success || decoded_count_1 > 1U)
            {
                return CMD_ERR_BAD_ARGS;
            }

            // Sanitize input characters (only 0 and 1 here, binary flag)
            if(is_param_character_ok(temp1_param, decoded_count_1, allowed_characters, ref_values_count))
            {
                smoothing_enabled &= temp1_param[0] == '1';
            }
            else
            {
                // Reject wrong input
                return CMD_ERR_BAD_ARGS;
            }
        }

        char temp2_marker[] = "TEMP2=";
        char* temp2 = strstr(request->arguments, temp2_marker);
        char temp2_param[TEMP_BUFF_LENGTH] = {0};
        uint8_t decoded_count_2 = 0;
        if(temp2 != NULL)
        {
            // clang-format off
            bool decoding_success = extract_numerical_parameter(request,
                                                                temp2_marker,
                                                                temp2_param,
                                                                TEMP_BUFF_LENGTH,
                                                                MAX_PARSED_DIGIT_UINT,
                                                                &decoded_count_2);
            // clang-format on
            if(false == decoding_success || decoded_count_2 > 1U)
            {
                return CMD_ERR_BAD_ARGS;
            }

            // Sanitize input characters (only 0 and 1 here, binary flag)
            if(is_param_character_ok(temp2_param, decoded_count_2, allowed_characters, ref_values_count))
            {
                smoothing_enabled &= temp2_param[0] == '1';
            }
            else
            {
                // Reject wrong input
                return CMD_ERR_BAD_ARGS;
            }
        }

        // Happens when payload only contains a "=" with nothing inside.
        if(NULL == temp1 && NULL == temp2)
        {
            return CMD_ERR_BAD_ARGS;
        }
        // For now, both single sensor assignment are merged into one.
        // When we have individual smoothing capability, we may selectively assign the values.

        app_context->config.smoothing_enabled = smoothing_enabled;
        return write_empty_payload(payload_length);
    }

    // Both-sensors form only: "0" | "1".
    if(0 == strcasecmp(request->arguments, "0"))
    {
        app_context->config.smoothing_enabled = false;
    }
    else if(0 == strcasecmp(request->arguments, "1"))
    {
        app_context->config.smoothing_enabled = true;
    }
    else
    {
        return CMD_ERR_BAD_ARGS;
    }

    return write_empty_payload(payload_length);
}

command_error_t cmd_get_smoothing(const command_message_t* request, char* payload, uint16_t payload_capacity, uint16_t* payload_length)
{
    CHECK_CONTEXT();

    const unsigned smooth = app_context->config.smoothing_enabled ? 1U : 0U;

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
    CHECK_CONTEXT();

    (void)request;

    const config_t* config = &(app_context->config);
    if(config->working_mode != MODE_AUTO_LOGGING)
    {
        return CMD_ERR_BAD_STATE;
    }

    // Parse logging rate
    const char* rate = NULL;
    if(false == auto_logging_rate_to_string(config->auto_logging_rate, &rate))
    {
        (void)auto_logging_rate_to_string(LOGGING_RATE_UNKNOWN, &rate);
    }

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
    CHECK_CONTEXT();

    (void)payload;
    (void)payload_capacity;

    if(app_context->config.working_mode != MODE_AUTO_LOGGING)
    {
        return CMD_ERR_BAD_STATE;
    }

    // Decode logging rate
    auto_logging_rates_t rate;
    if((request->args_length == 0U) || false == auto_logging_rate_from_string((uint8_t)request->args_length, request->arguments, &rate)
       || (rate == LOGGING_RATE_STOPPED))
    {
        return CMD_ERR_BAD_ARGS;
    }

    app_context->config.auto_logging_rate = rate;
    return write_empty_payload(payload_length);
}

// ---------------------------------------------------------------------------
// Drafts: subsystems not wired yet (ring buffer C bridge, paginated session, RTC, calibration)
// ---------------------------------------------------------------------------

command_error_t cmd_get_temp(const command_message_t* request, char* payload, uint16_t payload_capacity, uint16_t* payload_length)
{
    CHECK_CONTEXT();

    (void)request;

    ring_buffer_sample_t* sample;
    ring_buffer_status_t status;
    status = ring_buffer_get_current(&(app_context->ring_buffer), &sample);
    if(RING_BUFFER_OK != status)
    {
        // Empty ring buffer: no sample held in memory.
        return CMD_ERR_NOT_FOUND;
    }

    bool temp1_ok = temperature_sample_is_valid(&(sample->probe_1));
    bool temp2_ok = temperature_sample_is_valid(&(sample->probe_2));

    const char* format = "TEMP1=%s,TEMP2=%s,TIMESTAMP=%u";

    char temp1_corrected_str[TEMP_BUFF_LENGTH] = {0};
    char temp2_corrected_str[TEMP_BUFF_LENGTH] = {0};

    if(temp1_ok)
    {
        format_tenths_celsius(temp1_corrected_str, TEMP_BUFF_LENGTH, sample->probe_1.corrected);
    }
    else
    {
        strcpy(temp1_corrected_str, "NA");
    }

    if(temp2_ok)
    {
        format_tenths_celsius(temp2_corrected_str, TEMP_BUFF_LENGTH, sample->probe_2.corrected);
    }
    else
    {
        strcpy(temp2_corrected_str, "NA");
    }

    const int written = snprintf(payload, payload_capacity, format, temp1_corrected_str, temp2_corrected_str, sample->timestamp);
    if((written < 0) || ((uint32_t)written >= payload_capacity))
    {
        return CMD_ERR_BAD_ARGS;
    }
    *payload_length = (uint16_t)written;
    return CMD_ERR_OK;
}

command_error_t cmd_get_temp_uncalibrated(const command_message_t* request, char* payload, uint16_t payload_capacity, uint16_t* payload_length)
{
    CHECK_CONTEXT();

    (void)request;

    ring_buffer_sample_t* sample;
    ring_buffer_status_t status;
    status = ring_buffer_get_current(&(app_context->ring_buffer), &sample);
    if(RING_BUFFER_OK != status)
    {
        return CMD_ERR_NOT_FOUND;
    }

    bool temp1_ok = temperature_sample_is_valid(&(sample->probe_1));
    bool temp2_ok = temperature_sample_is_valid(&(sample->probe_2));

    const char* format = "TUNCAL1=%s,TUNCAL2=%s,TIMESTAMP=%u";

    char temp1_uncal_str[TEMP_BUFF_LENGTH] = {0};
    char temp2_uncal_str[TEMP_BUFF_LENGTH] = {0};

    if(temp1_ok)
    {
        format_raw_celsius(temp1_uncal_str, TEMP_BUFF_LENGTH, sample->probe_1.unfiltered);
    }
    else
    {
        strcpy(temp1_uncal_str, "NA");
    }

    if(temp2_ok)
    {
        format_raw_celsius(temp2_uncal_str, TEMP_BUFF_LENGTH, sample->probe_2.unfiltered);
    }
    else
    {
        strcpy(temp2_uncal_str, "NA");
    }

    const int written = snprintf(payload, payload_capacity, format, temp1_uncal_str, temp2_uncal_str, sample->timestamp);
    if((written < 0) || ((uint32_t)written >= payload_capacity))
    {
        return CMD_ERR_BAD_ARGS;
    }
    *payload_length = (uint16_t)written;
    return CMD_ERR_OK;
}

command_error_t cmd_set_current_temperature(const command_message_t* request, char* payload, uint16_t payload_capacity, uint16_t* payload_length)
{
    (void)payload;
    (void)payload_capacity;

    // Validate the argument (Celsius reference temperature) even though the calibration
    // module is not wired yet. First character must be a digit: rejects signs, leading
    // whitespace and non-numeric tokens ("nan", "inf") that strtod would otherwise accept.
    char* end = NULL;
    const double celsius = strtod(request->arguments, &end);
    if((request->args_length == 0U) || false == isdigit((unsigned char)request->arguments[0]) || (end == request->arguments) || (*end != '\0')
       || (celsius < 0.0) || (celsius > 1024.0))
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

    // Validate the argument (unix epoch seconds, digits only) even though no RTC module is wired yet.
    // strtoull (not strtoul): on 32-bit targets unsigned long is 32 bits wide, which made the
    // UINT32_MAX bound check dead code and let overflowing or negative inputs through.
    char* end = NULL;
    const unsigned long long epoch = strtoull(request->arguments, &end, 10);
    if((request->args_length == 0U) || false == isdigit((unsigned char)request->arguments[0]) || (end == request->arguments) || (*end != '\0')
       || (epoch > UINT32_MAX))
    {
        return CMD_ERR_BAD_ARGS;
    }

    // TODO: RTC module (hardware/rtc is not driven anywhere yet).
    *payload_length = 0;
    return CMD_ERR_NOT_IMPLEMENTED;
}

command_error_t cmd_clear_memory(const command_message_t* request, char* payload, uint16_t payload_capacity, uint16_t* payload_length)
{
    CHECK_CONTEXT();

    (void)request;
    (void)payload;
    (void)payload_capacity;

    // MUST terminate any active paginated session (protocol doc), like CMD_SET_MODE.
    session_clear(true);

    ring_buffer_status_t status = ring_buffer_clear(&app_context->ring_buffer, true);
    if(RING_BUFFER_OK != status)
    {
        // Defensive: CHECK_CONTEXT() already guarantees an attached buffer.
        return CMD_ERR_UNKNOWN;
    }

    return write_empty_payload(payload_length);
}

// ############################################################################################################
// ########################## Local static functions implementations ###########################################
// ############################################################################################################

// SET/CANCEL ack: empty payload (protocol doc: OK|<NAME>|<SEQ> with an empty payload).
static command_error_t write_empty_payload(uint16_t* payload_length)
{
    *payload_length = 0;
    return CMD_ERR_OK;
}

static void format_tenths_celsius(char* const out, const uint16_t capacity, const uint16_t tenths)
{
    snprintf(out, capacity, "%u.%02u", tenths / 10U, (tenths % 10U) * 10U);
}

static void format_raw_celsius(char* const out, const uint16_t capacity, const uint16_t raw)
{
    snprintf(out, capacity, "%u.%02u", raw / 4U, (raw % 4U) * 25U);
}
