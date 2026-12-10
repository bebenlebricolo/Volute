// Host unit tests for the line reader (src/protocol/line_reader.c).
// Run on the PC with:  pio test -e native
// (excluded from the physical `pico` env via test_ignore in platformio.ini)

#include <unity.h>

#include <stdint.h>
#include <string.h>

#include "line_reader.h"

void setUp(void) {}

void tearDown(void)
{
    // Free every pool slot so each test starts with an empty pool.
    for (uint8_t i = 0; i < LINE_READER_MAX_INSTANCES; ++i)
    {
        line_reader_release_handle(i);
    }
}

// ---------------------------------------------------------------------------
// Handle pool
// ---------------------------------------------------------------------------

void test_register_returns_sequential_handles_then_fails_when_full(void)
{
    line_reader_handle_t h[LINE_READER_MAX_INSTANCES];
    for (uint8_t i = 0; i < LINE_READER_MAX_INSTANCES; ++i)
    {
        TEST_ASSERT_TRUE(line_reader_register_handle(&h[i]));
        TEST_ASSERT_EQUAL_UINT8(i, h[i]);
    }

    line_reader_handle_t extra = 0xAA;
    TEST_ASSERT_FALSE(line_reader_register_handle(&extra));
    TEST_ASSERT_EQUAL_UINT8(LINE_READER_INVALID_HANDLE, extra);

    // NULL out-param is rejected too.
    TEST_ASSERT_FALSE(line_reader_register_handle(NULL));
}

void test_release_frees_slot_and_reregister_reuses_it(void)
{
    line_reader_handle_t h0;
    line_reader_handle_t h1;
    TEST_ASSERT_TRUE(line_reader_register_handle(&h0));
    TEST_ASSERT_TRUE(line_reader_register_handle(&h1));
    TEST_ASSERT_EQUAL_UINT8(0, h0);
    TEST_ASSERT_EQUAL_UINT8(1, h1);

    line_reader_release_handle(h0);
    line_reader_handle_t h2;
    TEST_ASSERT_TRUE(line_reader_register_handle(&h2));
    TEST_ASSERT_EQUAL_UINT8(0, h2); // lowest free slot again
}

void test_bad_id_is_rejected_everywhere(void)
{
    uint32_t consumed = 0;
    char* line = NULL;
    uint32_t len = 0;
    const char* chunk = "A\n";

    TEST_ASSERT_EQUAL(LINE_READER_ERROR_INSTANCE_NOT_FOUND,
                      line_reader_read_buffer(LINE_READER_MAX_INSTANCES, chunk, 2, &consumed));
    TEST_ASSERT_EQUAL(LINE_READER_ERROR_INSTANCE_NOT_FOUND,
                      line_reader_read_buffer(LINE_READER_INVALID_HANDLE, chunk, 2, &consumed));
    TEST_ASSERT_EQUAL(LINE_READER_ERROR_INSTANCE_NOT_FOUND,
                      line_reader_get_full_line(LINE_READER_MAX_INSTANCES, &line, &len));
    TEST_ASSERT_EQUAL(LINE_READER_ERROR_INSTANCE_NOT_FOUND,
                      line_reader_clear(LINE_READER_MAX_INSTANCES));
}

void test_null_pointer_arguments_are_rejected(void)
{
    line_reader_handle_t h;
    TEST_ASSERT_TRUE(line_reader_register_handle(&h));
    uint32_t consumed = 0;
    char* line = NULL;
    uint32_t len = 0;
    const char* chunk = "A\n";

    TEST_ASSERT_EQUAL(LINE_READER_ERROR_NULL_POINTER,
                      line_reader_read_buffer(h, chunk, 2, NULL));
    TEST_ASSERT_EQUAL(LINE_READER_ERROR_NULL_POINTER,
                      line_reader_read_buffer(h, NULL, 2, &consumed));
    TEST_ASSERT_EQUAL(LINE_READER_ERROR_NULL_POINTER,
                      line_reader_get_full_line(h, NULL, &len));
    TEST_ASSERT_EQUAL(LINE_READER_ERROR_NULL_POINTER,
                      line_reader_get_full_line(h, &line, NULL));
}

// ---------------------------------------------------------------------------
// Basic line reassembly
// ---------------------------------------------------------------------------

void test_simple_line_in_one_chunk(void)
{
    line_reader_handle_t h;
    TEST_ASSERT_TRUE(line_reader_register_handle(&h));
    const char* chunk = "CMD|GET_TEMP|7|\n";
    uint32_t consumed = 0;

    TEST_ASSERT_EQUAL(LINE_READER_ERROR_OK,
                      line_reader_read_buffer(h, chunk, (uint32_t)strlen(chunk), &consumed));
    TEST_ASSERT_EQUAL_UINT32(strlen(chunk), consumed);

    char* line = NULL;
    uint32_t len = 0;
    TEST_ASSERT_EQUAL(LINE_READER_ERROR_OK, line_reader_get_full_line(h, &line, &len));
    TEST_ASSERT_EQUAL_UINT32(15, len); // without the '\n'
    TEST_ASSERT_EQUAL_STRING("CMD|GET_TEMP|7|", line);
    TEST_ASSERT_EQUAL('\0', line[len]); // NUL-terminated for the parser
}

void test_line_split_across_chunks(void)
{
    line_reader_handle_t h;
    TEST_ASSERT_TRUE(line_reader_register_handle(&h));
    uint32_t consumed = 0;
    char* line = NULL;
    uint32_t len = 0;

    TEST_ASSERT_EQUAL(LINE_READER_ERROR_READ_OK_NO_EOL,
                      line_reader_read_buffer(h, "CMD|GET_", 8, &consumed));
    TEST_ASSERT_EQUAL_UINT32(8, consumed);

    TEST_ASSERT_EQUAL(LINE_READER_ERROR_READ_OK_NO_EOL,
                      line_reader_read_buffer(h, "TEMP|7|", 7, &consumed));
    TEST_ASSERT_EQUAL_UINT32(7, consumed);

    TEST_ASSERT_EQUAL(LINE_READER_ERROR_OK,
                      line_reader_read_buffer(h, "\n", 1, &consumed));
    TEST_ASSERT_EQUAL_UINT32(1, consumed);

    TEST_ASSERT_EQUAL(LINE_READER_ERROR_OK, line_reader_get_full_line(h, &line, &len));
    TEST_ASSERT_EQUAL_STRING("CMD|GET_TEMP|7|", line);
    TEST_ASSERT_EQUAL_UINT32(15, len);
}

void test_crlf_termination_is_swallowed(void)
{
    line_reader_handle_t h;
    TEST_ASSERT_TRUE(line_reader_register_handle(&h));
    const char* chunk = "NEXT|9|\r\n";
    uint32_t consumed = 0;

    TEST_ASSERT_EQUAL(LINE_READER_ERROR_OK,
                      line_reader_read_buffer(h, chunk, (uint32_t)strlen(chunk), &consumed));
    TEST_ASSERT_EQUAL_UINT32(strlen(chunk), consumed);

    char* line = NULL;
    uint32_t len = 0;
    TEST_ASSERT_EQUAL(LINE_READER_ERROR_OK, line_reader_get_full_line(h, &line, &len));
    TEST_ASSERT_EQUAL_STRING("NEXT|9|", line); // no '\r' in the delivered line
    TEST_ASSERT_EQUAL_UINT32(7, len);
}

void test_empty_lines_are_ok_with_length_zero(void)
{
    line_reader_handle_t h;
    TEST_ASSERT_TRUE(line_reader_register_handle(&h));
    uint32_t consumed = 0;
    char* line = NULL;
    uint32_t len = 0xFFFF;

    TEST_ASSERT_EQUAL(LINE_READER_ERROR_OK, line_reader_read_buffer(h, "\n", 1, &consumed));
    TEST_ASSERT_EQUAL(LINE_READER_ERROR_OK, line_reader_get_full_line(h, &line, &len));
    TEST_ASSERT_EQUAL_UINT32(0, len);
    TEST_ASSERT_EQUAL('\0', line[0]);

    TEST_ASSERT_EQUAL(LINE_READER_ERROR_OK, line_reader_clear(h));
    TEST_ASSERT_EQUAL(LINE_READER_ERROR_OK, line_reader_read_buffer(h, "\r\n", 2, &consumed));
    TEST_ASSERT_EQUAL(LINE_READER_ERROR_OK, line_reader_get_full_line(h, &line, &len));
    TEST_ASSERT_EQUAL_UINT32(0, len); // CRLF-only line is empty too
}

void test_several_lines_in_one_chunk_are_reported_one_at_a_time(void)
{
    line_reader_handle_t h;
    TEST_ASSERT_TRUE(line_reader_register_handle(&h));
    const char* chunk = "A\nBB\nCCC\n";
    uint32_t consumed = 0;
    char* line = NULL;
    uint32_t len = 0;

    TEST_ASSERT_EQUAL(LINE_READER_ERROR_OK,
                      line_reader_read_buffer(h, chunk, (uint32_t)strlen(chunk), &consumed));
    TEST_ASSERT_EQUAL_UINT32(2, consumed); // stopped right after the first '\n'
    TEST_ASSERT_EQUAL(LINE_READER_ERROR_OK, line_reader_get_full_line(h, &line, &len));
    TEST_ASSERT_EQUAL_STRING("A", line);
    TEST_ASSERT_EQUAL(LINE_READER_ERROR_OK, line_reader_clear(h));

    TEST_ASSERT_EQUAL(LINE_READER_ERROR_OK,
                      line_reader_read_buffer(h, chunk + consumed, strlen(chunk) - consumed, &consumed));
    TEST_ASSERT_EQUAL_UINT32(3, consumed);
    TEST_ASSERT_EQUAL(LINE_READER_ERROR_OK, line_reader_get_full_line(h, &line, &len));
    TEST_ASSERT_EQUAL_STRING("BB", line);
    TEST_ASSERT_EQUAL(LINE_READER_ERROR_OK, line_reader_clear(h));

    TEST_ASSERT_EQUAL(LINE_READER_ERROR_OK,
                      line_reader_read_buffer(h, chunk + 2 + 3, 4, &consumed));
    TEST_ASSERT_EQUAL(LINE_READER_ERROR_OK, line_reader_get_full_line(h, &line, &len));
    TEST_ASSERT_EQUAL_STRING("CCC", line);
    TEST_ASSERT_EQUAL_UINT32(3, len);
}

void test_clear_resets_partial_line(void)
{
    line_reader_handle_t h;
    TEST_ASSERT_TRUE(line_reader_register_handle(&h));
    uint32_t consumed = 0;
    char* line = NULL;
    uint32_t len = 0;

    TEST_ASSERT_EQUAL(LINE_READER_ERROR_READ_OK_NO_EOL,
                      line_reader_read_buffer(h, "GARBAGE", 7, &consumed));
    TEST_ASSERT_EQUAL(LINE_READER_ERROR_OK, line_reader_clear(h));

    TEST_ASSERT_EQUAL(LINE_READER_ERROR_OK,
                      line_reader_read_buffer(h, "OK|1|\n", 6, &consumed));
    TEST_ASSERT_EQUAL(LINE_READER_ERROR_OK, line_reader_get_full_line(h, &line, &len));
    TEST_ASSERT_EQUAL_STRING("OK|1|", line); // no leftover from the cleared partial line
}

// ---------------------------------------------------------------------------
// Frame cap and resync
// ---------------------------------------------------------------------------

void test_line_at_exactly_max_length_is_accepted(void)
{
    line_reader_handle_t h;
    TEST_ASSERT_TRUE(line_reader_register_handle(&h));
    char chunk[LINE_READER_MAX_LINE_LENGTH + 2];
    memset(chunk, 'A', LINE_READER_MAX_LINE_LENGTH);
    chunk[LINE_READER_MAX_LINE_LENGTH] = '\n';
    chunk[LINE_READER_MAX_LINE_LENGTH + 1] = '\0';
    uint32_t consumed = 0;
    char* line = NULL;
    uint32_t len = 0;

    TEST_ASSERT_EQUAL(LINE_READER_ERROR_OK,
                      line_reader_read_buffer(h, chunk, LINE_READER_MAX_LINE_LENGTH + 1, &consumed));
    TEST_ASSERT_EQUAL(LINE_READER_ERROR_OK, line_reader_get_full_line(h, &line, &len));
    TEST_ASSERT_EQUAL_UINT32(LINE_READER_MAX_LINE_LENGTH, len);
    TEST_ASSERT_EQUAL('\0', line[len]);
}

void test_overlong_line_is_discarded_and_reader_resyncs_on_next_newline(void)
{
    line_reader_handle_t h;
    TEST_ASSERT_TRUE(line_reader_register_handle(&h));
    char big[LINE_READER_MAX_LINE_LENGTH + 8];
    memset(big, 'B', sizeof(big));
    uint32_t consumed = 0;
    char* line = NULL;
    uint32_t len = 0;

    // 136 'B' with no '\n': TOO_LONG is raised as soon as the 129th byte arrives.
    TEST_ASSERT_EQUAL(LINE_READER_ERROR_TOO_LONG,
                      line_reader_read_buffer(h, big, sizeof(big), &consumed));
    TEST_ASSERT_EQUAL_UINT32(LINE_READER_MAX_LINE_LENGTH + 1, consumed);

    // The rest of the overlong line is still discarded (resync mode)...
    TEST_ASSERT_EQUAL(LINE_READER_ERROR_READ_OK_NO_EOL,
                      line_reader_read_buffer(h, big + consumed, sizeof(big) - consumed, &consumed));

    // ...until the next '\n', which ends the resync; a fresh line then parses normally.
    TEST_ASSERT_EQUAL(LINE_READER_ERROR_READ_OK_NO_EOL,
                      line_reader_read_buffer(h, "\n", 1, &consumed));
    TEST_ASSERT_EQUAL(LINE_READER_ERROR_OK,
                      line_reader_read_buffer(h, "OK|1|\n", 6, &consumed));
    TEST_ASSERT_EQUAL(LINE_READER_ERROR_OK, line_reader_get_full_line(h, &line, &len));
    TEST_ASSERT_EQUAL_STRING("OK|1|", line);
}

void test_resync_consumes_the_terminating_newline_of_the_bad_line(void)
{
    line_reader_handle_t h;
    TEST_ASSERT_TRUE(line_reader_register_handle(&h));
    uint32_t consumed = 0;
    char* line = NULL;
    uint32_t len = 0;

    // Invalid char in the middle, then the rest of the bad line + a good line, same chunk.
    const char* chunk = "AB\rCD\nGOOD|2|\n";
    TEST_ASSERT_EQUAL(LINE_READER_ERROR_INVALID,
                      line_reader_read_buffer(h, chunk, (uint32_t)strlen(chunk), &consumed));
    // 'A','B' consumed, '\r' pending, 'C' triggers INVALID -> consumed up to and incl. 'C'.
    TEST_ASSERT_EQUAL_UINT32(4, consumed);

    // Re-feed the remainder: "D\nGOOD|2|\n" — "D\n" is discarded by the resync, then GOOD|2| parses.
    TEST_ASSERT_EQUAL(LINE_READER_ERROR_OK,
                      line_reader_read_buffer(h, chunk + consumed, strlen(chunk) - consumed, &consumed));
    TEST_ASSERT_EQUAL(LINE_READER_ERROR_OK, line_reader_get_full_line(h, &line, &len));
    TEST_ASSERT_EQUAL_STRING("GOOD|2|", line);
}

// ---------------------------------------------------------------------------
// Forbidden characters
// ---------------------------------------------------------------------------

void test_isolated_cr_is_invalid(void)
{
    line_reader_handle_t h;
    TEST_ASSERT_TRUE(line_reader_register_handle(&h));
    uint32_t consumed = 0;

    TEST_ASSERT_EQUAL(LINE_READER_ERROR_INVALID,
                      line_reader_read_buffer(h, "AB\rCD\n", 6, &consumed));
}

void test_magic_byte_and_embedded_nul_are_invalid(void)
{
    line_reader_handle_t h;
    TEST_ASSERT_TRUE(line_reader_register_handle(&h));
    uint32_t consumed = 0;

    TEST_ASSERT_EQUAL(LINE_READER_ERROR_INVALID,
                      line_reader_read_buffer(h, "\x80\x01\x02\n", 4, &consumed));
    TEST_ASSERT_EQUAL_UINT32(1, consumed); // stopped right after the magic byte

    // The rest of the bad line is discarded by the resync (up to and incl. its '\n').
    TEST_ASSERT_EQUAL(LINE_READER_ERROR_READ_OK_NO_EOL,
                      line_reader_read_buffer(h, "\x01\x02\n", 3, &consumed));
    TEST_ASSERT_EQUAL_UINT32(3, consumed);

    const char with_nul[] = { 'A', 'B', '\0', 'C', '\n' };
    TEST_ASSERT_EQUAL(LINE_READER_ERROR_INVALID,
                      line_reader_read_buffer(h, with_nul, sizeof(with_nul), &consumed));
    TEST_ASSERT_EQUAL_UINT32(3, consumed); // 'A','B' then the embedded NUL
}

// ---------------------------------------------------------------------------
// Instance independence
// ---------------------------------------------------------------------------

void test_two_instances_do_not_mix(void)
{
    line_reader_handle_t h_bt;
    line_reader_handle_t h_usb;
    TEST_ASSERT_TRUE(line_reader_register_handle(&h_bt));
    TEST_ASSERT_TRUE(line_reader_register_handle(&h_usb));
    TEST_ASSERT_NOT_EQUAL(h_bt, h_usb);
    uint32_t consumed = 0;
    char* line = NULL;
    uint32_t len = 0;

    TEST_ASSERT_EQUAL(LINE_READER_ERROR_READ_OK_NO_EOL,
                      line_reader_read_buffer(h_bt, "CMD|GET", 7, &consumed));
    TEST_ASSERT_EQUAL(LINE_READER_ERROR_READ_OK_NO_EOL,
                      line_reader_read_buffer(h_usb, "NEXT|", 5, &consumed));

    TEST_ASSERT_EQUAL(LINE_READER_ERROR_OK,
                      line_reader_read_buffer(h_bt, "_TEMP|1|\n", 9, &consumed));
    TEST_ASSERT_EQUAL(LINE_READER_ERROR_OK,
                      line_reader_read_buffer(h_usb, "2|\n", 3, &consumed));

    TEST_ASSERT_EQUAL(LINE_READER_ERROR_OK, line_reader_get_full_line(h_bt, &line, &len));
    TEST_ASSERT_EQUAL_STRING("CMD|GET_TEMP|1|", line);
    TEST_ASSERT_EQUAL(LINE_READER_ERROR_OK, line_reader_clear(h_bt));

    TEST_ASSERT_EQUAL(LINE_READER_ERROR_OK, line_reader_get_full_line(h_usb, &line, &len));
    TEST_ASSERT_EQUAL_STRING("NEXT|2|", line);
}

// ---------------------------------------------------------------------------

int main(int argc, char* argv[])
{
    (void)argc;
    (void)argv;

    UNITY_BEGIN();
    RUN_TEST(test_register_returns_sequential_handles_then_fails_when_full);
    RUN_TEST(test_release_frees_slot_and_reregister_reuses_it);
    RUN_TEST(test_bad_id_is_rejected_everywhere);
    RUN_TEST(test_null_pointer_arguments_are_rejected);
    RUN_TEST(test_simple_line_in_one_chunk);
    RUN_TEST(test_line_split_across_chunks);
    RUN_TEST(test_crlf_termination_is_swallowed);
    RUN_TEST(test_empty_lines_are_ok_with_length_zero);
    RUN_TEST(test_several_lines_in_one_chunk_are_reported_one_at_a_time);
    RUN_TEST(test_clear_resets_partial_line);
    RUN_TEST(test_line_at_exactly_max_length_is_accepted);
    RUN_TEST(test_overlong_line_is_discarded_and_reader_resyncs_on_next_newline);
    RUN_TEST(test_resync_consumes_the_terminating_newline_of_the_bad_line);
    RUN_TEST(test_isolated_cr_is_invalid);
    RUN_TEST(test_magic_byte_and_embedded_nul_are_invalid);
    RUN_TEST(test_two_instances_do_not_mix);
    return UNITY_END();
}
