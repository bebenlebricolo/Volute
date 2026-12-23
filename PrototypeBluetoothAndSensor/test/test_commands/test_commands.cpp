// Host unit tests for the command protocol layer (frame parser + wire name resolvers).
// Run on the PC with:  pio test -e native
// (excluded from the physical `pico` env via test_ignore in platformio.ini)
//
// Covered contract (see docs/BluetoothLinkProtocol.md):
//  - the parser splits the frame IN PLACE: the input line buffer is mutable and every
//    top-level '|' becomes a '\0'
//  - the line discipline hands over NUL-terminated lines, without the trailing '\n',
//    with the terminator at buffer[buffer_length]
//  - only client -> device frames parse (CMD, NEXT); OK/ERR/EVT never do
//  - an unknown command name still parses: the dispatcher owns the semantics

#include <unity.h>

#include <cstdint>
#include <string.h>

#include "command_dispatcher.h"
#include "command_encoder.h"
#include "command_parser.h"
#include "command_resolver.h"

#include "config.h"

#include "app_context.h"
#include "command_handlers.h"

// ---------------------------------------------------------------------------
// helpers
// ---------------------------------------------------------------------------

// The parser splits the frame in place, so each parse needs its own mutable buffer.
static char line_buffer[256];

static bool parse_copy(const char* line, command_message_t* msg)
{
    size_t len = strlen(line);
    if(len >= sizeof(line_buffer))
    {
        return false;
    }
    memcpy(line_buffer, line, len + 1U);
    return command_parser_parse_message(line_buffer, (uint32_t)len, msg);
}

// Application context the handlers are pre-wired to: re-initialized before each test so
// the ring buffer and the sliding windows start from a clean state.
static app_context_t test_context;
static ring_buffer_sample_t test_storage[8];

static void push_test_sample(const uint16_t index,
                             const uint16_t timestamp,
                             const uint16_t p1_corrected,
                             const uint16_t p1_unfiltered,
                             const uint16_t p2_corrected,
                             const uint16_t p2_unfiltered)
{
    ring_buffer_sample_t sample = {0};
    sample.index = index;
    sample.timestamp = timestamp;
    sample.probe_1.corrected = p1_corrected;
    sample.probe_1.unfiltered = p1_unfiltered;
    sample.probe_2.corrected = p2_corrected;
    sample.probe_2.unfiltered = p2_unfiltered;
    ring_buffer_push(&test_context.ring_buffer, &sample);
}

void setUp(void)
{
    // Handlers are pre-wired to the application context: app_context_init resets the
    // configuration state each test relies on (config_init on the context config).
    app_context_init(&test_context);
    ring_buffer_init(&test_context.ring_buffer, test_storage, 8U);
    command_handlers_init(&test_context);
}
void tearDown(void) {}

// ---------------------------------------------------------------------------
// parser: CMD frames
// ---------------------------------------------------------------------------

void test_cmd_canonical_frame(void)
{
    command_message_t msg{};
    TEST_ASSERT_TRUE(parse_copy("CMD|SET_MODE|42|server", &msg));
    TEST_ASSERT_EQUAL_INT(MESSAGE_TYPE_COMMAND, msg.header.type);
    TEST_ASSERT_EQUAL_STRING("SET_MODE", msg.header.command_name);
    TEST_ASSERT_EQUAL_UINT32(42U, msg.header.request_id);
    TEST_ASSERT_EQUAL_STRING("server", msg.arguments);
    TEST_ASSERT_EQUAL_UINT32(6U, msg.args_length);
}

void test_cmd_empty_args_with_trailing_separator(void)
{
    command_message_t msg{};
    TEST_ASSERT_TRUE(parse_copy("CMD|GET_STATUS|7|", &msg));
    TEST_ASSERT_EQUAL_UINT32(7U, msg.header.request_id);
    TEST_ASSERT_EQUAL_UINT32(0U, msg.args_length);
    TEST_ASSERT_EQUAL_UINT8('\0', msg.arguments[0]);
}

void test_cmd_no_trailing_separator(void)
{
    // The ARGS separator may be omitted: the arguments view points at the final
    // terminator (a valid empty string, not NULL).
    command_message_t msg{};
    TEST_ASSERT_TRUE(parse_copy("CMD|GET_STATUS|7", &msg));
    TEST_ASSERT_EQUAL_UINT32(0U, msg.args_length);
    TEST_ASSERT_NOT_NULL(msg.arguments);
    TEST_ASSERT_EQUAL_UINT8('\0', msg.arguments[0]);
}

void test_cmd_seq_uint32_max(void)
{
    command_message_t msg{};
    TEST_ASSERT_TRUE(parse_copy("CMD|GET_STATUS|4294967295|", &msg));
    TEST_ASSERT_EQUAL_UINT32(4294967295U, msg.header.request_id);
}

void test_cmd_unknown_name_still_parses(void)
{
    // The parser owns the framing only: an unknown command name is a valid frame,
    // the dispatcher answers it with ERR|<NAME>|<SEQ>|UNKNOWN_CMD.
    command_message_t msg{};
    TEST_ASSERT_TRUE(parse_copy("CMD|TOTALLY_UNKNOWN|9|x", &msg));
    TEST_ASSERT_EQUAL_STRING("TOTALLY_UNKNOWN", msg.header.command_name);
    TEST_ASSERT_EQUAL_UINT32(9U, msg.header.request_id);
    TEST_ASSERT_EQUAL_STRING("x", msg.arguments);
}

// ---------------------------------------------------------------------------
// parser: NEXT frames
// ---------------------------------------------------------------------------

void test_next_frame(void)
{
    command_message_t msg{};
    TEST_ASSERT_TRUE(parse_copy("NEXT|43", &msg));
    TEST_ASSERT_EQUAL_INT(MESSAGE_TYPE_NEXT, msg.header.type);
    TEST_ASSERT_NULL(msg.header.command_name);
    TEST_ASSERT_EQUAL_UINT32(43U, msg.header.request_id);
    TEST_ASSERT_NULL(msg.arguments);
    TEST_ASSERT_EQUAL_UINT32(0U, msg.args_length);
}

void test_next_extra_field_rejected(void)
{
    command_message_t msg{};
    TEST_ASSERT_FALSE(parse_copy("NEXT|43|extra", &msg));
}

// ---------------------------------------------------------------------------
// parser: malformed frames are rejected
// ---------------------------------------------------------------------------

void test_pipe_in_payload_rejected(void)
{
    // A fifth field means a '|' inside a payload: forbidden by the grammar.
    command_message_t msg{};
    TEST_ASSERT_FALSE(parse_copy("CMD|SET_MODE|42|ser|ver", &msg));
}

void test_non_numeric_seq_rejected(void)
{
    command_message_t msg{};
    TEST_ASSERT_FALSE(parse_copy("CMD|SET_MODE|abc|server", &msg));
}

void test_seq_overflow_rejected(void)
{
    // A SEQ token that does not fit in 32 bits is a malformed frame, not a
    // wrapped-around correlation id.
    command_message_t msg{};
    TEST_ASSERT_FALSE(parse_copy("CMD|SET_MODE|99999999999|", &msg));
}

void test_empty_command_name_rejected(void)
{
    command_message_t msg{};
    TEST_ASSERT_FALSE(parse_copy("CMD||42|server", &msg));
}

void test_device_to_client_frames_rejected(void)
{
    // OK/ERR/EVT are device -> client frames: never valid requests.
    command_message_t msg{};
    TEST_ASSERT_FALSE(parse_copy("OK|GET_TEMP|1|p1=21.00", &msg));
    TEST_ASSERT_FALSE(parse_copy("ERR|GET_TEMP|1|BAD_ARGS", &msg));
    TEST_ASSERT_FALSE(parse_copy("EVT|TEMP|100,21.00,22.00", &msg));
}

void test_embedded_newline_rejected(void)
{
    // Line discipline leftovers: not part of a clean frame.
    command_message_t msg{};
    TEST_ASSERT_FALSE(parse_copy("CMD|SET_MODE|42|ser\nver", &msg));
}

void test_empty_line_and_null_buffer_rejected(void)
{
    command_message_t msg{};
    TEST_ASSERT_FALSE(parse_copy("", &msg));
    TEST_ASSERT_FALSE(command_parser_parse_message(NULL, 5U, &msg));
    TEST_ASSERT_FALSE(command_parser_parse_message(line_buffer, 0U, &msg));
    TEST_ASSERT_FALSE(command_parser_parse_message(line_buffer, 4U, NULL));
}

void test_missing_terminator_rejected(void)
{
    // The terminator is expected at buffer[buffer_length]: sabotage it and check
    // the parser does not read past the announced length.
    char bad[16] = "CMD|GET_TEMP|1|";
    uint32_t len = (uint32_t)strlen(bad);
    bad[len] = 'x';

    command_message_t msg{};
    TEST_ASSERT_FALSE(command_parser_parse_message(bad, len, &msg));
}

// ---------------------------------------------------------------------------
// resolvers: wire name <-> enum round trips
// ---------------------------------------------------------------------------

void test_command_resolver_round_trip(void)
{
    const char* name = NULL;

    TEST_ASSERT_TRUE(command_resolver_get_command_name(CMD_SET_MODE, &name));
    TEST_ASSERT_EQUAL_STRING("SET_MODE", name);
    TEST_ASSERT_EQUAL_INT(CMD_SET_MODE, command_resolver_decode_command("SET_MODE"));

    // Unknown wire names decode to CMD_UNKNOWN
    TEST_ASSERT_EQUAL_INT(CMD_UNKNOWN, command_resolver_decode_command("TOTALLY_UNKNOWN"));

    // Out of range codes carry no name and leave the out parameter untouched
    const char* untouched = "untouched";
    TEST_ASSERT_FALSE(command_resolver_get_command_name(CMD_UNKNOWN, (char const**)&untouched));
    TEST_ASSERT_EQUAL_STRING("untouched", untouched);
}

void test_message_type_resolver_round_trip(void)
{
    const char* name = NULL;

    TEST_ASSERT_TRUE(command_resolver_get_message_type_name(MESSAGE_TYPE_NEXT, &name));
    TEST_ASSERT_EQUAL_STRING("NEXT", name);
    TEST_ASSERT_EQUAL_INT(MESSAGE_TYPE_NEXT, command_resolver_decode_message_type("NEXT"));

    TEST_ASSERT_EQUAL_INT(MESSAGE_TYPE_UNKNOWN, command_resolver_decode_message_type("WAT"));
}

void test_error_resolver_round_trip(void)
{
    const char* name = NULL;

    TEST_ASSERT_TRUE(command_resolver_get_error_name(CMD_ERR_RANGE_LOST, &name));
    TEST_ASSERT_EQUAL_STRING("RANGE_LOST", name);
    TEST_ASSERT_EQUAL_INT(CMD_ERR_RANGE_LOST, command_resolver_decode_error("RANGE_LOST"));

    // Unknown wire tokens decode to CMD_ERR_UNKNOWN
    TEST_ASSERT_EQUAL_INT(CMD_ERR_UNKNOWN, command_resolver_decode_error("NOPE"));

    // CMD_ERR_OK (success marker) and the sentinel carry no wire name
    const char* untouched = "untouched";
    TEST_ASSERT_FALSE(command_resolver_get_error_name(CMD_ERR_OK, (char const**)&untouched));
    TEST_ASSERT_EQUAL_STRING("untouched", untouched);
    TEST_ASSERT_FALSE(command_resolver_get_error_name(CMD_ERR__COMMON_END, (char const**)&untouched));
}

// ---------------------------------------------------------------------------
// encoder: response/error/event frames
// ---------------------------------------------------------------------------

void test_encoder_ok_frame(void)
{
    response_message_t response{};
    response.header.type = MESSAGE_TYPE_OK;
    response.header.command_name = "SET_MODE";
    response.header.request_id = 42U;
    response.payload = (char*)"server";
    response.payload_length = 6U;

    char line[64] = {0};
    uint32_t length = 0U;
    TEST_ASSERT_TRUE(command_encoder_write_response(&response, line, sizeof(line), &length));
    TEST_ASSERT_EQUAL_STRING("OK|SET_MODE|42|server\n", line);
    TEST_ASSERT_EQUAL_UINT32(22U, length);
}

void test_encoder_ok_empty_payload(void)
{
    response_message_t response{};
    response.header.type = MESSAGE_TYPE_OK;
    response.header.command_name = "GET_STATUS";
    response.header.request_id = 7U;
    response.payload = (char*)"";
    response.payload_length = 0U;

    char line[64] = {0};
    uint32_t length = 0U;
    TEST_ASSERT_TRUE(command_encoder_write_response(&response, line, sizeof(line), &length));
    TEST_ASSERT_EQUAL_STRING("OK|GET_STATUS|7|\n", line);
}

void test_encoder_error_frame(void)
{
    error_message_t error{};
    error.header.type = MESSAGE_TYPE_ERROR;
    error.header.command_name = "GET_TEMP_RANGE";
    error.header.request_id = 43U;
    error.error_code = CMD_ERR_RANGE_LOST;

    char line[64] = {0};
    uint32_t length = 0U;
    TEST_ASSERT_TRUE(command_encoder_write_error(&error, line, sizeof(line), &length));
    TEST_ASSERT_EQUAL_STRING("ERR|GET_TEMP_RANGE|43|RANGE_LOST\n", line);
    TEST_ASSERT_EQUAL_UINT32(33U, length);
}

void test_encoder_refuses_invalid_input(void)
{
    char line[64] = {0};
    uint32_t length = 0U;

    // Type mismatch: an OK encoder never writes an ERR verb (and vice versa)
    response_message_t wrong_type{};
    wrong_type.header.type = MESSAGE_TYPE_ERROR;
    wrong_type.header.command_name = "GET_TEMP";
    TEST_ASSERT_FALSE(command_encoder_write_response(&wrong_type, line, sizeof(line), &length));

    // CMD_ERR_OK has no wire name: an ERR frame always carries an actual error
    error_message_t ok_error{};
    ok_error.header.type = MESSAGE_TYPE_ERROR;
    ok_error.header.command_name = "GET_TEMP";
    ok_error.error_code = CMD_ERR_OK;
    TEST_ASSERT_FALSE(command_encoder_write_error(&ok_error, line, sizeof(line), &length));

    // Forbidden characters would corrupt the frame
    response_message_t dirty{};
    dirty.header.type = MESSAGE_TYPE_OK;
    dirty.header.command_name = "SET_MODE";
    dirty.payload = (char*)"ser|ver";
    dirty.payload_length = 7U;
    TEST_ASSERT_FALSE(command_encoder_write_response(&dirty, line, sizeof(line), &length));

    // Output buffer too small
    response_message_t big{};
    big.header.type = MESSAGE_TYPE_OK;
    big.header.command_name = "GET_TEMP_RANGE";
    big.payload = (char*)"0,100,21.00,21.00,22.00,22.00";
    big.payload_length = 29U;
    TEST_ASSERT_FALSE(command_encoder_write_response(&big, line, 16U, &length));
}

void test_encoder_event_frame(void)
{
    event_message_t event{};
    event.type = MESSAGE_TYPE_EVENT;
    event.event_name = "TEMP";
    event.payload = (char*)"100,21.00,22.00";
    event.payload_length = 15U;

    char line[64] = {0};
    uint32_t length = 0U;
    TEST_ASSERT_TRUE(command_encoder_write_event(&event, line, sizeof(line), &length));
    TEST_ASSERT_EQUAL_STRING("EVT|TEMP|100,21.00,22.00\n", line);
    TEST_ASSERT_EQUAL_UINT32(25U, length);
}

// ---------------------------------------------------------------------------
// dispatcher: routing and response formatting (real handlers, static table)
// ---------------------------------------------------------------------------

void test_dispatch_unknown_command(void)
{
    command_message_t msg{};
    TEST_ASSERT_TRUE(parse_copy("CMD|NOPE|1|", &msg));

    char line[256] = {0};
    TEST_ASSERT_EQUAL_UINT32(strlen("ERR|NOPE|1|UNKNOWN_CMD\n"), command_dispatcher_dispatch(&msg, line, sizeof(line)));
    TEST_ASSERT_EQUAL_STRING("ERR|NOPE|1|UNKNOWN_CMD\n", line);
}

void test_dispatch_not_implemented(void)
{
    // CMD_SET_RTC_TIME is wired but its subsystem (RTC) has not landed: the handler
    // validates the args then answers NOT_IMPLEMENTED.
    command_message_t msg{};
    TEST_ASSERT_TRUE(parse_copy("CMD|SET_TIME|2|1767225600", &msg));

    char line[256] = {0};
    TEST_ASSERT_EQUAL_UINT32(strlen("ERR|SET_TIME|2|NOT_IMPLEMENTED\n"), command_dispatcher_dispatch(&msg, line, sizeof(line)));
    TEST_ASSERT_EQUAL_STRING("ERR|SET_TIME|2|NOT_IMPLEMENTED\n", line);
}

void test_dispatch_set_mode(void)
{
    command_message_t msg{};
    TEST_ASSERT_TRUE(parse_copy("CMD|SET_MODE|42|server", &msg));

    char line[256] = {0};
    // Responses always use the canonical uppercase token form (protocol doc), even when
    // the request carried a lowercase token.
    TEST_ASSERT_EQUAL_UINT32(strlen("OK|SET_MODE|42|SERVER\n"), command_dispatcher_dispatch(&msg, line, sizeof(line)));
    TEST_ASSERT_EQUAL_STRING("OK|SET_MODE|42|SERVER\n", line);

    // The handler applied the mode through the application context config
    TEST_ASSERT_EQUAL_INT(MODE_SERVER, test_context.config.working_mode);

    // And back to auto-logging
    TEST_ASSERT_TRUE(parse_copy("CMD|SET_MODE|43|auto", &msg));
    TEST_ASSERT_EQUAL_UINT32(strlen("OK|SET_MODE|43|AUTO\n"), command_dispatcher_dispatch(&msg, line, sizeof(line)));
    TEST_ASSERT_EQUAL_INT(MODE_AUTO_LOGGING, test_context.config.working_mode);
}

void test_dispatch_set_mode_bad_args(void)
{
    command_message_t msg{};
    TEST_ASSERT_TRUE(parse_copy("CMD|SET_MODE|9|fast", &msg));

    char line[256] = {0};
    TEST_ASSERT_EQUAL_UINT32(strlen("ERR|SET_MODE|9|BAD_ARGS\n"), command_dispatcher_dispatch(&msg, line, sizeof(line)));
    TEST_ASSERT_EQUAL_STRING("ERR|SET_MODE|9|BAD_ARGS\n", line);

    // Invalid token: the configuration is left untouched
    TEST_ASSERT_EQUAL_INT(MODE_AUTO_LOGGING, test_context.config.working_mode);
}

void test_dispatch_get_info(void)
{
    command_message_t msg{};
    TEST_ASSERT_TRUE(parse_copy("CMD|GET_INFO|1|", &msg));

    char line[256] = {0};
    TEST_ASSERT_EQUAL_UINT32(strlen("OK|GET_INFO|1|PROT=1,FW=0.1.0,HW=PICO\n"), command_dispatcher_dispatch(&msg, line, sizeof(line)));
    TEST_ASSERT_EQUAL_STRING("OK|GET_INFO|1|PROT=1,FW=0.1.0,HW=PICO\n", line);
}

void test_dispatch_next_without_session(void)
{
    command_message_t msg{};
    TEST_ASSERT_TRUE(parse_copy("NEXT|43", &msg));

    char line[256] = {0};
    TEST_ASSERT_EQUAL_UINT32(strlen("ERR|NEXT|43|BAD_STATE\n"), command_dispatcher_dispatch(&msg, line, sizeof(line)));
    TEST_ASSERT_EQUAL_STRING("ERR|NEXT|43|BAD_STATE\n", line);
}

void test_dispatch_get_temp_empty_buffer(void)
{
    command_message_t msg{};
    TEST_ASSERT_TRUE(parse_copy("CMD|GET_TEMP|20|", &msg));

    char line[256] = {0};
    TEST_ASSERT_EQUAL_UINT32(strlen("ERR|GET_TEMP|20|NOT_FOUND\n"), command_dispatcher_dispatch(&msg, line, sizeof(line)));
    TEST_ASSERT_EQUAL_STRING("ERR|GET_TEMP|20|NOT_FOUND\n", line);
}

void test_dispatch_get_temp_with_sample(void)
{
    // `corrected` holds tenths of a degree: 235 -> 23.50 °C. Probe 2 is invalid -> NA.
    push_test_sample(1U, 100U, 235U, 94U, 0U, TEMP_SAMPLE_INVALID_BIT);

    command_message_t msg{};
    TEST_ASSERT_TRUE(parse_copy("CMD|GET_TEMP|21|", &msg));

    char line[256] = {0};
    TEST_ASSERT_EQUAL_UINT32(strlen("OK|GET_TEMP|21|TEMP1=23.50,TEMP2=NA,TIMESTAMP=100\n"), command_dispatcher_dispatch(&msg, line, sizeof(line)));
    TEST_ASSERT_EQUAL_STRING("OK|GET_TEMP|21|TEMP1=23.50,TEMP2=NA,TIMESTAMP=100\n", line);
}

void test_dispatch_get_temp_uncal_with_sample(void)
{
    // `unfiltered` holds raw MAX6675 UQ10.2 quarter-degrees: 94 -> 23.50 °C, 93 -> 23.25 °C.
    push_test_sample(1U, 100U, 0U, 94U, 0U, 93U);

    command_message_t msg{};
    TEST_ASSERT_TRUE(parse_copy("CMD|GET_TEMP_UNCAL|22|", &msg));

    char line[256] = {0};
    TEST_ASSERT_EQUAL_UINT32(strlen("OK|GET_TEMP_UNCAL|22|TUNCAL1=23.50,TUNCAL2=23.25,TIMESTAMP=100\n"), command_dispatcher_dispatch(&msg, line, sizeof(line)));
    TEST_ASSERT_EQUAL_STRING("OK|GET_TEMP_UNCAL|22|TUNCAL1=23.50,TUNCAL2=23.25,TIMESTAMP=100\n", line);
}

void test_dispatch_set_and_get_window_size(void)
{
    command_message_t msg{};
    char line[256] = {0};

    TEST_ASSERT_TRUE(parse_copy("CMD|SET_WINDOW_SIZE|23|3", &msg));
    TEST_ASSERT_EQUAL_UINT32(strlen("OK|SET_WINDOW_SIZE|23|\n"), command_dispatcher_dispatch(&msg, line, sizeof(line)));
    TEST_ASSERT_EQUAL_STRING("OK|SET_WINDOW_SIZE|23|\n", line);
    TEST_ASSERT_EQUAL_UINT8(3U, test_context.config.smoothing_window_size);

    TEST_ASSERT_TRUE(parse_copy("CMD|GET_WINDOW_SIZE|24|", &msg));
    TEST_ASSERT_EQUAL_UINT32(strlen("OK|GET_WINDOW_SIZE|24|TEMP1=3,TEMP2=3\n"), command_dispatcher_dispatch(&msg, line, sizeof(line)));
    TEST_ASSERT_EQUAL_STRING("OK|GET_WINDOW_SIZE|24|TEMP1=3,TEMP2=3\n", line);

    // Above SLIDING_WINDOW_BUFFER_SIZE (5): rejected, windows and config untouched.
    TEST_ASSERT_TRUE(parse_copy("CMD|SET_WINDOW_SIZE|25|6", &msg));
    TEST_ASSERT_EQUAL_UINT32(strlen("ERR|SET_WINDOW_SIZE|25|BAD_ARGS\n"), command_dispatcher_dispatch(&msg, line, sizeof(line)));
    TEST_ASSERT_EQUAL_STRING("ERR|SET_WINDOW_SIZE|25|BAD_ARGS\n", line);

    TEST_ASSERT_TRUE(parse_copy("CMD|GET_WINDOW_SIZE|26|", &msg));
    TEST_ASSERT_EQUAL_UINT32(strlen("OK|GET_WINDOW_SIZE|26|TEMP1=3,TEMP2=3\n"), command_dispatcher_dispatch(&msg, line, sizeof(line)));
    TEST_ASSERT_EQUAL_STRING("OK|GET_WINDOW_SIZE|26|TEMP1=3,TEMP2=3\n", line);
    TEST_ASSERT_EQUAL_UINT8(3U, test_context.config.smoothing_window_size);
}

void test_dispatch_set_and_get_smoothing(void)
{
    command_message_t msg{};
    char line[256] = {0};

    // Both-sensors form: "0" | "1"
    TEST_ASSERT_TRUE(parse_copy("CMD|SET_SMOOTHING|30|0", &msg));
    TEST_ASSERT_EQUAL_UINT32(strlen("OK|SET_SMOOTHING|30|\n"), command_dispatcher_dispatch(&msg, line, sizeof(line)));
    TEST_ASSERT_EQUAL_STRING("OK|SET_SMOOTHING|30|\n", line);
    TEST_ASSERT_FALSE(test_context.config.smoothing_enabled);

    TEST_ASSERT_TRUE(parse_copy("CMD|SET_SMOOTHING|31|1", &msg));
    TEST_ASSERT_EQUAL_UINT32(strlen("OK|SET_SMOOTHING|31|\n"), command_dispatcher_dispatch(&msg, line, sizeof(line)));
    TEST_ASSERT_TRUE(test_context.config.smoothing_enabled);

    // Multi-sensor form: merged into the single shared flag (AND of the provided values)
    TEST_ASSERT_TRUE(parse_copy("CMD|SET_SMOOTHING|32|TEMP1=1,TEMP2=0", &msg));
    TEST_ASSERT_EQUAL_UINT32(strlen("OK|SET_SMOOTHING|32|\n"), command_dispatcher_dispatch(&msg, line, sizeof(line)));
    TEST_ASSERT_FALSE(test_context.config.smoothing_enabled);

    TEST_ASSERT_TRUE(parse_copy("CMD|SET_SMOOTHING|33|TEMP2=1", &msg));
    TEST_ASSERT_EQUAL_UINT32(strlen("OK|SET_SMOOTHING|33|\n"), command_dispatcher_dispatch(&msg, line, sizeof(line)));
    TEST_ASSERT_TRUE(test_context.config.smoothing_enabled);

    // GET mirror: both-sensors form and single-sensor form
    TEST_ASSERT_TRUE(parse_copy("CMD|GET_SMOOTHING|34|", &msg));
    TEST_ASSERT_EQUAL_UINT32(strlen("OK|GET_SMOOTHING|34|TEMP1=1,TEMP2=1\n"), command_dispatcher_dispatch(&msg, line, sizeof(line)));
    TEST_ASSERT_EQUAL_STRING("OK|GET_SMOOTHING|34|TEMP1=1,TEMP2=1\n", line);

    TEST_ASSERT_TRUE(parse_copy("CMD|GET_SMOOTHING|35|TEMP1", &msg));
    TEST_ASSERT_EQUAL_UINT32(strlen("OK|GET_SMOOTHING|35|TEMP1=1\n"), command_dispatcher_dispatch(&msg, line, sizeof(line)));
    TEST_ASSERT_EQUAL_STRING("OK|GET_SMOOTHING|35|TEMP1=1\n", line);
}

void test_dispatch_set_smoothing_bad_args(void)
{
    command_message_t msg{};
    char line[256] = {0};

    // Empty parameter: regression test — used to be silently accepted (decoded_count == 0)
    // and disabled the smoothing while answering OK.
    TEST_ASSERT_TRUE(parse_copy("CMD|SET_SMOOTHING|40|TEMP1=", &msg));
    TEST_ASSERT_EQUAL_UINT32(strlen("ERR|SET_SMOOTHING|40|BAD_ARGS\n"), command_dispatcher_dispatch(&msg, line, sizeof(line)));
    TEST_ASSERT_EQUAL_STRING("ERR|SET_SMOOTHING|40|BAD_ARGS\n", line);

    // Non binary value
    TEST_ASSERT_TRUE(parse_copy("CMD|SET_SMOOTHING|41|TEMP1=5", &msg));
    TEST_ASSERT_EQUAL_UINT32(strlen("ERR|SET_SMOOTHING|41|BAD_ARGS\n"), command_dispatcher_dispatch(&msg, line, sizeof(line)));

    // Too many digits for a binary flag
    TEST_ASSERT_TRUE(parse_copy("CMD|SET_SMOOTHING|42|TEMP1=12", &msg));
    TEST_ASSERT_EQUAL_UINT32(strlen("ERR|SET_SMOOTHING|42|BAD_ARGS\n"), command_dispatcher_dispatch(&msg, line, sizeof(line)));

    // Unknown marker
    TEST_ASSERT_TRUE(parse_copy("CMD|SET_SMOOTHING|43|FOO=1", &msg));
    TEST_ASSERT_EQUAL_UINT32(strlen("ERR|SET_SMOOTHING|43|BAD_ARGS\n"), command_dispatcher_dispatch(&msg, line, sizeof(line)));

    // All rejected: the configuration is left untouched (default is smoothing enabled)
    TEST_ASSERT_TRUE(test_context.config.smoothing_enabled);
}

void test_dispatch_numeric_args_are_strict(void)
{
    command_message_t msg{};
    char line[256] = {0};

    // strtoul/strtod silently accept leading whitespace and signs: rejected now.
    TEST_ASSERT_TRUE(parse_copy("CMD|SET_WINDOW_SIZE|50| 3", &msg));
    TEST_ASSERT_EQUAL_UINT32(strlen("ERR|SET_WINDOW_SIZE|50|BAD_ARGS\n"), command_dispatcher_dispatch(&msg, line, sizeof(line)));
    TEST_ASSERT_EQUAL_STRING("ERR|SET_WINDOW_SIZE|50|BAD_ARGS\n", line);

    TEST_ASSERT_TRUE(parse_copy("CMD|SET_WINDOW_SIZE|51|+3", &msg));
    TEST_ASSERT_EQUAL_UINT32(strlen("ERR|SET_WINDOW_SIZE|51|BAD_ARGS\n"), command_dispatcher_dispatch(&msg, line, sizeof(line)));

    // strtod("nan") used to pass the range checks (NaN comparisons are always false)
    TEST_ASSERT_TRUE(parse_copy("CMD|SET_TEMP_CAL|52|nan", &msg));
    TEST_ASSERT_EQUAL_UINT32(strlen("ERR|SET_TEMP_CAL|52|BAD_ARGS\n"), command_dispatcher_dispatch(&msg, line, sizeof(line)));

    // Negative epoch: also rejected on 32-bit targets (strtoull fix)
    TEST_ASSERT_TRUE(parse_copy("CMD|SET_TIME|53|-1", &msg));
    TEST_ASSERT_EQUAL_UINT32(strlen("ERR|SET_TIME|53|BAD_ARGS\n"), command_dispatcher_dispatch(&msg, line, sizeof(line)));

    // Valid inputs still behave as before
    TEST_ASSERT_TRUE(parse_copy("CMD|SET_WINDOW_SIZE|54|3", &msg));
    TEST_ASSERT_EQUAL_UINT32(strlen("OK|SET_WINDOW_SIZE|54|\n"), command_dispatcher_dispatch(&msg, line, sizeof(line)));

    TEST_ASSERT_TRUE(parse_copy("CMD|SET_TIME|55|1767225600", &msg));
    TEST_ASSERT_EQUAL_UINT32(strlen("ERR|SET_TIME|55|NOT_IMPLEMENTED\n"), command_dispatcher_dispatch(&msg, line, sizeof(line)));
}

void test_dispatch_clear_memory(void)
{
    push_test_sample(1U, 100U, 235U, 94U, 235U, 94U);

    command_message_t msg{};
    char line[256] = {0};

    TEST_ASSERT_TRUE(parse_copy("CMD|CLEAR_MEMORY|27|", &msg));
    TEST_ASSERT_EQUAL_UINT32(strlen("OK|CLEAR_MEMORY|27|\n"), command_dispatcher_dispatch(&msg, line, sizeof(line)));
    TEST_ASSERT_EQUAL_STRING("OK|CLEAR_MEMORY|27|\n", line);

    // Buffer emptied: the temperature handlers now report NOT_FOUND.
    TEST_ASSERT_TRUE(parse_copy("CMD|GET_TEMP|28|", &msg));
    TEST_ASSERT_EQUAL_UINT32(strlen("ERR|GET_TEMP|28|NOT_FOUND\n"), command_dispatcher_dispatch(&msg, line, sizeof(line)));
    TEST_ASSERT_EQUAL_STRING("ERR|GET_TEMP|28|NOT_FOUND\n", line);
}

void test_dispatch_refuses_invalid_input(void)
{
    char line[256] = {0};

    TEST_ASSERT_EQUAL_UINT32(0U, command_dispatcher_dispatch(NULL, line, sizeof(line)));

    command_message_t msg{};
    TEST_ASSERT_TRUE(parse_copy("CMD|CLEAR_MEMORY|2|", &msg));
    TEST_ASSERT_EQUAL_UINT32(0U, command_dispatcher_dispatch(&msg, line, 0U));
}

int main(int argc, char* argv[])
{
    (void)argc;
    (void)argv;

    UNITY_BEGIN();

    // CMD frames
    RUN_TEST(test_cmd_canonical_frame);
    RUN_TEST(test_cmd_empty_args_with_trailing_separator);
    RUN_TEST(test_cmd_no_trailing_separator);
    RUN_TEST(test_cmd_seq_uint32_max);
    RUN_TEST(test_cmd_unknown_name_still_parses);

    // NEXT frames
    RUN_TEST(test_next_frame);
    RUN_TEST(test_next_extra_field_rejected);

    // Malformed frames
    RUN_TEST(test_pipe_in_payload_rejected);
    RUN_TEST(test_non_numeric_seq_rejected);
    RUN_TEST(test_seq_overflow_rejected);
    RUN_TEST(test_empty_command_name_rejected);
    RUN_TEST(test_device_to_client_frames_rejected);
    RUN_TEST(test_embedded_newline_rejected);
    RUN_TEST(test_empty_line_and_null_buffer_rejected);
    RUN_TEST(test_missing_terminator_rejected);

    // Resolvers
    RUN_TEST(test_command_resolver_round_trip);
    RUN_TEST(test_message_type_resolver_round_trip);
    RUN_TEST(test_error_resolver_round_trip);

    // Encoder
    RUN_TEST(test_encoder_ok_frame);
    RUN_TEST(test_encoder_ok_empty_payload);
    RUN_TEST(test_encoder_error_frame);
    RUN_TEST(test_encoder_refuses_invalid_input);
    RUN_TEST(test_encoder_event_frame);

    // Dispatcher
    RUN_TEST(test_dispatch_unknown_command);
    RUN_TEST(test_dispatch_not_implemented);
    RUN_TEST(test_dispatch_set_mode);
    RUN_TEST(test_dispatch_set_mode_bad_args);
    RUN_TEST(test_dispatch_get_info);
    RUN_TEST(test_dispatch_next_without_session);
    RUN_TEST(test_dispatch_get_temp_empty_buffer);
    RUN_TEST(test_dispatch_get_temp_with_sample);
    RUN_TEST(test_dispatch_get_temp_uncal_with_sample);
    RUN_TEST(test_dispatch_set_and_get_window_size);
    RUN_TEST(test_dispatch_set_and_get_smoothing);
    RUN_TEST(test_dispatch_set_smoothing_bad_args);
    RUN_TEST(test_dispatch_numeric_args_are_strict);
    RUN_TEST(test_dispatch_clear_memory);
    RUN_TEST(test_dispatch_refuses_invalid_input);

    return UNITY_END();
}
