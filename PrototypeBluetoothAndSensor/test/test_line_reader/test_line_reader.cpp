// Host unit tests for the protocol line reader (src/protocol/line_reader.c).
// Run on the PC with:  pio test -e native
// (excluded from the physical `pico` env via test_ignore in platformio.ini)
//
// Contract under test (ring-buffer implementation, one command at a time):
//  - feed each RX chunk once: line_reader_read_buffer(handle, chunk, n)
//  - LINE_READER_ERROR_OK -> one complete command ready via line_reader_get_full_line();
//    anything chained after its '\n' is dropped (HTTP-like)
//  - '\n' terminates, '\r\n' tolerated (even split across chunks), isolated '\r' -> INVALID
//  - byte >= 0x80 or embedded '\0' -> INVALID; command > 128 bytes -> TOO_LONG; both resync on '\n'

#include <unity.h>

#include <stdint.h>
#include <stdbool.h>
#include <string.h>

#include "line_reader.h"

void setUp(void)
{
    // Release every pool slot so each test starts with a clean pool.
    for (uint8_t i = 0U; i < LINE_READER_MAX_INSTANCES; i++)
    {
        line_reader_release_handle(i);
    }
}

void tearDown(void) {}

static line_reader_handle_t register_test_handle(void)
{
    line_reader_handle_t h = LINE_READER_INVALID_HANDLE;
    TEST_ASSERT_TRUE(line_reader_register_handle(&h));
    TEST_ASSERT_NOT_EQUAL(LINE_READER_INVALID_HANDLE, h);
    return h;
}

// ---------------------------------------------------------------------------
// Handle pool
// ---------------------------------------------------------------------------

void test_register_release_and_pool_exhaustion(void)
{
    TEST_ASSERT_FALSE(line_reader_register_handle(NULL));

    line_reader_handle_t h0, h1, h2, h3 = LINE_READER_INVALID_HANDLE;
    TEST_ASSERT_TRUE(line_reader_register_handle(&h0));
    TEST_ASSERT_TRUE(line_reader_register_handle(&h1));
    TEST_ASSERT_TRUE(line_reader_register_handle(&h2));
    TEST_ASSERT_FALSE(line_reader_register_handle(&h3)); // pool full
    TEST_ASSERT_EQUAL(LINE_READER_INVALID_HANDLE, h3);

    line_reader_release_handle(h1);

    // Out-of-range / released handles are rejected everywhere.
    TEST_ASSERT_EQUAL(LINE_READER_ERROR_INSTANCE_NOT_FOUND,
                      line_reader_read_buffer(LINE_READER_MAX_INSTANCES, "A\n", 2));
    TEST_ASSERT_EQUAL(LINE_READER_ERROR_INSTANCE_NOT_FOUND,
                      line_reader_read_buffer(h1, "A\n", 2)); // h1 was released
    char* line = NULL;
    uint32_t len = 0;
    TEST_ASSERT_EQUAL(LINE_READER_ERROR_INSTANCE_NOT_FOUND,
                      line_reader_get_full_line(h1, &line, &len));

    TEST_ASSERT_TRUE(line_reader_register_handle(&h3)); // freed slot is reusable
    TEST_ASSERT_EQUAL(h1, h3);
}

// ---------------------------------------------------------------------------
// Argument validation
// ---------------------------------------------------------------------------

void test_null_pointer_arguments_are_rejected(void)
{
    line_reader_handle_t h = register_test_handle();
    char* line = NULL;
    uint32_t len = 0;

    TEST_ASSERT_EQUAL(LINE_READER_ERROR_NULL_POINTER, line_reader_read_buffer(h, NULL, 2));
    TEST_ASSERT_EQUAL(LINE_READER_ERROR_NULL_POINTER, line_reader_read_buffer(h, NULL, 0));
    TEST_ASSERT_EQUAL(LINE_READER_ERROR_NULL_POINTER, line_reader_get_full_line(h, NULL, &len));
    TEST_ASSERT_EQUAL(LINE_READER_ERROR_NULL_POINTER, line_reader_get_full_line(h, &line, NULL));
}

// ---------------------------------------------------------------------------
// Basic command reassembly
// ---------------------------------------------------------------------------

void test_simple_command_in_one_chunk(void)
{
    line_reader_handle_t h = register_test_handle();
    char* line = NULL;
    uint32_t len = 0;

    TEST_ASSERT_EQUAL(LINE_READER_ERROR_OK,
                      line_reader_read_buffer(h, "CMD|GET_TEMP|7|\n", 16));
    TEST_ASSERT_EQUAL(LINE_READER_ERROR_OK, line_reader_get_full_line(h, &line, &len));
    TEST_ASSERT_EQUAL_STRING("CMD|GET_TEMP|7|", line);
    TEST_ASSERT_EQUAL_UINT32(15U, len);
}

void test_get_full_line_siphons_and_resets_the_reader(void)
{
    line_reader_handle_t h = register_test_handle();
    char* line = NULL;
    uint32_t len = 0;

    TEST_ASSERT_EQUAL(LINE_READER_ERROR_OK, line_reader_read_buffer(h, "AAA\n", 4));
    TEST_ASSERT_EQUAL(LINE_READER_ERROR_OK, line_reader_get_full_line(h, &line, &len));
    TEST_ASSERT_EQUAL_STRING("AAA", line);

    // No separate clear: the siphon already reset the reader. A second get_full_line without a
    // new command has nothing to return...
    TEST_ASSERT_EQUAL(LINE_READER_ERROR_UNKNOWN, line_reader_get_full_line(h, &line, &len));

    // ...and the next command works right away (fresh state, no leftover).
    TEST_ASSERT_EQUAL(LINE_READER_ERROR_OK, line_reader_read_buffer(h, "BB\n", 3));
    TEST_ASSERT_EQUAL(LINE_READER_ERROR_OK, line_reader_get_full_line(h, &line, &len));
    TEST_ASSERT_EQUAL_STRING("BB", line);
    TEST_ASSERT_EQUAL_UINT32(2U, len);
}

void test_command_split_across_chunks(void)
{
    line_reader_handle_t h = register_test_handle();
    char* line = NULL;
    uint32_t len = 0;

    TEST_ASSERT_EQUAL(LINE_READER_ERROR_READ_OK_NO_EOL, line_reader_read_buffer(h, "CMD|", 4));
    TEST_ASSERT_EQUAL(LINE_READER_ERROR_OK, line_reader_read_buffer(h, "GET|\n", 5));
    TEST_ASSERT_EQUAL(LINE_READER_ERROR_OK, line_reader_get_full_line(h, &line, &len));
    TEST_ASSERT_EQUAL_STRING("CMD|GET|", line);
}

void test_crlf_termination_is_swallowed(void)
{
    line_reader_handle_t h = register_test_handle();
    char* line = NULL;
    uint32_t len = 0;

    TEST_ASSERT_EQUAL(LINE_READER_ERROR_OK, line_reader_read_buffer(h, "AB\r\n", 4));
    TEST_ASSERT_EQUAL(LINE_READER_ERROR_OK, line_reader_get_full_line(h, &line, &len));
    TEST_ASSERT_EQUAL_STRING("AB", line);
}

void test_crlf_split_across_chunks_is_swallowed(void)
{
    line_reader_handle_t h = register_test_handle();
    char* line = NULL;
    uint32_t len = 0;

    TEST_ASSERT_EQUAL(LINE_READER_ERROR_READ_OK_NO_EOL, line_reader_read_buffer(h, "AB\r", 3));
    TEST_ASSERT_EQUAL(LINE_READER_ERROR_OK, line_reader_read_buffer(h, "\n", 1));
    TEST_ASSERT_EQUAL(LINE_READER_ERROR_OK, line_reader_get_full_line(h, &line, &len));
    TEST_ASSERT_EQUAL_STRING("AB", line);
}

void test_empty_line_is_ok_with_length_zero(void)
{
    line_reader_handle_t h = register_test_handle();
    char* line = NULL;
    uint32_t len = 0xFF;

    TEST_ASSERT_EQUAL(LINE_READER_ERROR_OK, line_reader_read_buffer(h, "\n", 1));
    TEST_ASSERT_EQUAL(LINE_READER_ERROR_OK, line_reader_get_full_line(h, &line, &len));
    TEST_ASSERT_EQUAL_UINT32(0U, len);
    TEST_ASSERT_EQUAL_STRING("", line);
}

// ---------------------------------------------------------------------------
// One command at a time: chained commands, first taken, rest dropped
// ---------------------------------------------------------------------------

void test_chained_commands_first_is_taken_rest_is_dropped(void)
{
    line_reader_handle_t h = register_test_handle();
    char* line = NULL;
    uint32_t len = 0;

    // "AAA\nBBB\n" in one chunk: only AAA comes out, BBB is dropped with the rest.
    TEST_ASSERT_EQUAL(LINE_READER_ERROR_OK, line_reader_read_buffer(h, "AAA\nBBB\n", 8));
    TEST_ASSERT_EQUAL(LINE_READER_ERROR_OK, line_reader_get_full_line(h, &line, &len));
    TEST_ASSERT_EQUAL_STRING("AAA", line);

    // BBB never shows up: the next chunk starts a fresh command.
    TEST_ASSERT_EQUAL(LINE_READER_ERROR_OK, line_reader_read_buffer(h, "CCC\n", 4));
    TEST_ASSERT_EQUAL(LINE_READER_ERROR_OK, line_reader_get_full_line(h, &line, &len));
    TEST_ASSERT_EQUAL_STRING("CCC", line);
}

// ---------------------------------------------------------------------------
// Invalid content and resync
// ---------------------------------------------------------------------------

void test_isolated_cr_is_invalid_and_resyncs(void)
{
    line_reader_handle_t h = register_test_handle();
    char* line = NULL;
    uint32_t len = 0;

    // 'X' after '\r' -> isolated '\r' -> INVALID; the trailing '\n' resyncs.
    TEST_ASSERT_EQUAL(LINE_READER_ERROR_INVALID, line_reader_read_buffer(h, "AB\rX\n", 5));
    TEST_ASSERT_EQUAL(LINE_READER_ERROR_OK, line_reader_read_buffer(h, "OK\n", 3));
    TEST_ASSERT_EQUAL(LINE_READER_ERROR_OK, line_reader_get_full_line(h, &line, &len));
    TEST_ASSERT_EQUAL_STRING("OK", line);
}

void test_two_cr_in_a_row_is_invalid(void)
{
    line_reader_handle_t h = register_test_handle();
    TEST_ASSERT_EQUAL(LINE_READER_ERROR_INVALID, line_reader_read_buffer(h, "A\r\r\n", 4));
}

void test_high_bit_byte_is_invalid(void)
{
    line_reader_handle_t h = register_test_handle();
    char chunk[] = { 'A', (char)0x80, '\n' };
    TEST_ASSERT_EQUAL(LINE_READER_ERROR_INVALID, line_reader_read_buffer(h, chunk, sizeof(chunk)));
}

void test_embedded_nul_is_invalid(void)
{
    line_reader_handle_t h = register_test_handle();
    char chunk[] = { 'A', '\0', '\n' };
    TEST_ASSERT_EQUAL(LINE_READER_ERROR_INVALID, line_reader_read_buffer(h, chunk, sizeof(chunk)));
}

void test_resync_within_same_chunk_recovers_later_command(void)
{
    line_reader_handle_t h = register_test_handle();
    char* line = NULL;
    uint32_t len = 0;

    // Garbage line, then a valid command in the SAME chunk: the valid one wins.
    char chunk[] = { 'A', (char)0x80, 'B', '\n', 'O', 'K', '\n' };
    TEST_ASSERT_EQUAL(LINE_READER_ERROR_OK, line_reader_read_buffer(h, chunk, sizeof(chunk)));
    TEST_ASSERT_EQUAL(LINE_READER_ERROR_OK, line_reader_get_full_line(h, &line, &len));
    TEST_ASSERT_EQUAL_STRING("OK", line);
}

// ---------------------------------------------------------------------------
// Frame cap (128 bytes)
// ---------------------------------------------------------------------------

void test_command_at_exactly_max_length_is_accepted(void)
{
    line_reader_handle_t h = register_test_handle();
    char chunk[LINE_READER_MAX_LINE_LENGTH + 1];
    memset(chunk, 'A', LINE_READER_MAX_LINE_LENGTH);
    chunk[LINE_READER_MAX_LINE_LENGTH] = '\n';

    char* line = NULL;
    uint32_t len = 0;
    TEST_ASSERT_EQUAL(LINE_READER_ERROR_OK,
                      line_reader_read_buffer(h, chunk, sizeof(chunk)));
    TEST_ASSERT_EQUAL(LINE_READER_ERROR_OK, line_reader_get_full_line(h, &line, &len));
    TEST_ASSERT_EQUAL_UINT32(LINE_READER_MAX_LINE_LENGTH, len);
    TEST_ASSERT_EQUAL_UINT8('A', line[0]);
    TEST_ASSERT_EQUAL_UINT8('A', line[LINE_READER_MAX_LINE_LENGTH - 1U]);
}

void test_overlong_command_is_discarded_and_resyncs_on_next_chunk(void)
{
    line_reader_handle_t h = register_test_handle();
    char* line = NULL;
    uint32_t len = 0;

    char big[LINE_READER_MAX_LINE_LENGTH + 1];
    memset(big, 'X', sizeof(big)); // 129 bytes, no '\n'
    TEST_ASSERT_EQUAL(LINE_READER_ERROR_TOO_LONG,
                      line_reader_read_buffer(h, big, sizeof(big)));

    // Resync: the next '\n' only ends the discarded garbage.
    TEST_ASSERT_EQUAL(LINE_READER_ERROR_READ_OK_NO_EOL, line_reader_read_buffer(h, "\n", 1));

    // The reader is usable again afterwards.
    TEST_ASSERT_EQUAL(LINE_READER_ERROR_OK, line_reader_read_buffer(h, "OK\n", 3));
    TEST_ASSERT_EQUAL(LINE_READER_ERROR_OK, line_reader_get_full_line(h, &line, &len));
    TEST_ASSERT_EQUAL_STRING("OK", line);
}

void test_overlong_then_valid_in_same_chunk(void)
{
    line_reader_handle_t h = register_test_handle();
    char* line = NULL;
    uint32_t len = 0;

    // 129 X's (TOO_LONG at the 129th), then '\n' resyncs, then a valid command — same chunk.
    char chunk[LINE_READER_MAX_LINE_LENGTH + 5];
    memset(chunk, 'X', LINE_READER_MAX_LINE_LENGTH + 1);
    chunk[LINE_READER_MAX_LINE_LENGTH + 1] = '\n';
    chunk[LINE_READER_MAX_LINE_LENGTH + 2] = 'O';
    chunk[LINE_READER_MAX_LINE_LENGTH + 3] = 'K';
    chunk[LINE_READER_MAX_LINE_LENGTH + 4] = '\n';

    TEST_ASSERT_EQUAL(LINE_READER_ERROR_OK,
                      line_reader_read_buffer(h, chunk, sizeof(chunk)));
    TEST_ASSERT_EQUAL(LINE_READER_ERROR_OK, line_reader_get_full_line(h, &line, &len));
    TEST_ASSERT_EQUAL_STRING("OK", line);
}

// ---------------------------------------------------------------------------
// Instances are independent
// ---------------------------------------------------------------------------

void test_two_instances_do_not_mix(void)
{
    line_reader_handle_t h1 = register_test_handle();
    line_reader_handle_t h2 = register_test_handle();
    char* line = NULL;
    uint32_t len = 0;

    TEST_ASSERT_EQUAL(LINE_READER_ERROR_READ_OK_NO_EOL, line_reader_read_buffer(h1, "AAA", 3));
    TEST_ASSERT_EQUAL(LINE_READER_ERROR_OK, line_reader_read_buffer(h2, "B\n", 2));

    TEST_ASSERT_EQUAL(LINE_READER_ERROR_OK, line_reader_get_full_line(h2, &line, &len));
    TEST_ASSERT_EQUAL_STRING("B", line);

    TEST_ASSERT_EQUAL(LINE_READER_ERROR_OK, line_reader_read_buffer(h1, "A\n", 2));
    TEST_ASSERT_EQUAL(LINE_READER_ERROR_OK, line_reader_get_full_line(h1, &line, &len));
    TEST_ASSERT_EQUAL_STRING("AAAA", line); // h1 kept its partial "AAA" across calls
}

int main(int argc, char* argv[])
{
    (void)argc;
    (void)argv;

    UNITY_BEGIN();
    RUN_TEST(test_register_release_and_pool_exhaustion);
    RUN_TEST(test_null_pointer_arguments_are_rejected);
    RUN_TEST(test_simple_command_in_one_chunk);
    RUN_TEST(test_get_full_line_siphons_and_resets_the_reader);
    RUN_TEST(test_command_split_across_chunks);
    RUN_TEST(test_crlf_termination_is_swallowed);
    RUN_TEST(test_crlf_split_across_chunks_is_swallowed);
    RUN_TEST(test_empty_line_is_ok_with_length_zero);
    RUN_TEST(test_chained_commands_first_is_taken_rest_is_dropped);
    RUN_TEST(test_isolated_cr_is_invalid_and_resyncs);
    RUN_TEST(test_two_cr_in_a_row_is_invalid);
    RUN_TEST(test_high_bit_byte_is_invalid);
    RUN_TEST(test_embedded_nul_is_invalid);
    RUN_TEST(test_resync_within_same_chunk_recovers_later_command);
    RUN_TEST(test_command_at_exactly_max_length_is_accepted);
    RUN_TEST(test_overlong_command_is_discarded_and_resyncs_on_next_chunk);
    RUN_TEST(test_overlong_then_valid_in_same_chunk);
    RUN_TEST(test_two_instances_do_not_mix);
    return UNITY_END();
}
