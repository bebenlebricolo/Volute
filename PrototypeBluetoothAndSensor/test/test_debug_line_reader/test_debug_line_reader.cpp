// Host unit tests for the debug line reader (src/tools/debug_line_reader.c).
// Run on the PC with:  pio test -e native
// (excluded from the physical `pico` env via test_ignore in platformio.ini)
//
// Contract under test (ring-buffer implementation):
//  - messages are terminated by EOL (0x00) or ETX (0x03), emitted as '\n' via config.write()
//  - '\r' is silently swallowed, '\n' is preserved (multiline payloads)
//  - a full internal buffer (128 bytes without EOM) is flushed raw -> DEBUG_READER_ERROR_READ_OK_FLUSHED
//  - one complete message per flush -> DEBUG_READER_ERROR_OK, partial data -> ..._READ_OK_NO_EOL
//  - NULL buffer -> DEBUG_READER_ERROR_ARG (no poll mode)
//  - debug_line_reader_flush_all(warn) purges everything pending, optionally appending
//    "[... Partial message]\n" when the tail is not newline-terminated

#include <unity.h>

#include <stdint.h>
#include <stdbool.h>
#include <string.h>

#include "debug_line_reader.h"

// The debug reader emits through the configured write handler: capture it here.
// (Plain C buffer on purpose: the native test binaries must stay free of C++ stdlib symbols.)
static char g_out[4096];
static size_t g_out_len;
static int g_write_calls;

static size_t capture_write(const char* s, size_t n)
{
    if (g_out_len + n < sizeof(g_out))
    {
        memcpy(g_out + g_out_len, s, n);
        g_out_len += n;
        g_out[g_out_len] = '\0';
    }
    g_write_calls++;
    return n;
}

static size_t capture_print(const char* s)   { return capture_write(s, strlen(s)); }
static size_t capture_println(const char* s)
{
    size_t n = capture_write(s, strlen(s));
    if (g_out_len < sizeof(g_out) - 1U)
    {
        g_out[g_out_len++] = '\n';
        g_out[g_out_len] = '\0';
    }
    return n + 1U;
}

void setUp(void)
{
    // The debug reader is a singleton with persistent state: purge any leftover pending
    // bytes from the previous test, then clear the capture buffer.
    (void)debug_line_reader_flush_all(false);
    g_out_len = 0;
    g_out[0] = '\0';
    g_write_calls = 0;
}

void tearDown(void) {}

// ---------------------------------------------------------------------------
// Argument handling
// ---------------------------------------------------------------------------

void test_null_buffer_returns_arg(void)
{
    TEST_ASSERT_EQUAL(DEBUG_READER_ERROR_ARG, debug_line_reader_read_buffer(NULL, 3));
    TEST_ASSERT_EQUAL(DEBUG_READER_ERROR_ARG, debug_line_reader_read_buffer(NULL, 0));
}

// ---------------------------------------------------------------------------
// Message termination and emission
// ---------------------------------------------------------------------------

void test_simple_message_on_eol_is_written_with_newline(void)
{
    char chunk[] = { 'h', 'e', 'l', 'l', 'o', 0x00 };
    TEST_ASSERT_EQUAL(DEBUG_READER_ERROR_OK, debug_line_reader_read_buffer(chunk, sizeof(chunk)));
    TEST_ASSERT_EQUAL_STRING("hello\n", g_out);
    TEST_ASSERT_EQUAL_INT(1, g_write_calls); // one write() per complete message
}

void test_etx_also_terminates_a_message(void)
{
    char chunk[] = { 'h', 'i', 0x03 };
    TEST_ASSERT_EQUAL(DEBUG_READER_ERROR_OK, debug_line_reader_read_buffer(chunk, sizeof(chunk)));
    TEST_ASSERT_EQUAL_STRING("hi\n", g_out);
}

void test_empty_message_emits_bare_newline(void)
{
    char chunk[] = { 0x00 };
    TEST_ASSERT_EQUAL(DEBUG_READER_ERROR_OK, debug_line_reader_read_buffer(chunk, sizeof(chunk)));
    TEST_ASSERT_EQUAL_STRING("\n", g_out);
}

void test_carriage_returns_are_swallowed(void)
{
    char chunk[] = { 'a', '\r', 'b', '\r', 0x00 };
    TEST_ASSERT_EQUAL(DEBUG_READER_ERROR_OK, debug_line_reader_read_buffer(chunk, sizeof(chunk)));
    TEST_ASSERT_EQUAL_STRING("ab\n", g_out);
}

void test_newline_is_preserved_for_multiline_payloads(void)
{
    char chunk[] = { 'a', '\n', 'b', 0x00 };
    TEST_ASSERT_EQUAL(DEBUG_READER_ERROR_OK, debug_line_reader_read_buffer(chunk, sizeof(chunk)));
    TEST_ASSERT_EQUAL_STRING("a\nb\n", g_out);
}

void test_no_eom_returns_no_eol_and_no_output(void)
{
    char chunk[] = "abc";
    TEST_ASSERT_EQUAL(DEBUG_READER_ERROR_READ_OK_NO_EOL, debug_line_reader_read_buffer(chunk, 3));
    TEST_ASSERT_EQUAL_UINT32((uint32_t)(0), (uint32_t)g_out_len);
    TEST_ASSERT_EQUAL_INT(0, g_write_calls);
}

// ---------------------------------------------------------------------------
// Chunking: messages spanning chunks, several messages per chunk
// ---------------------------------------------------------------------------

void test_message_split_across_chunks_is_reassembled(void)
{
    char a[] = "hel";
    char b[] = { 'l', 'o', 0x00 };
    TEST_ASSERT_EQUAL(DEBUG_READER_ERROR_READ_OK_NO_EOL, debug_line_reader_read_buffer(a, 3));
    TEST_ASSERT_EQUAL(DEBUG_READER_ERROR_OK, debug_line_reader_read_buffer(b, sizeof(b)));
    TEST_ASSERT_EQUAL_STRING("hello\n", g_out);
}

void test_several_messages_in_one_chunk_are_all_emitted(void)
{
    char chunk[] = { 'A', 0x00, 'B', 0x00 };
    TEST_ASSERT_EQUAL(DEBUG_READER_ERROR_OK, debug_line_reader_read_buffer(chunk, sizeof(chunk)));
    TEST_ASSERT_EQUAL_STRING("A\nB\n", g_out);
    TEST_ASSERT_EQUAL_INT(2, g_write_calls); // one flush (write) per message
}

void test_bytes_after_eom_stay_pending_for_the_next_message(void)
{
    char chunk[] = { 'a', 'b', 0x00, 'c', 'd' };
    TEST_ASSERT_EQUAL(DEBUG_READER_ERROR_OK, debug_line_reader_read_buffer(chunk, sizeof(chunk)));
    TEST_ASSERT_EQUAL_STRING("ab\n", g_out);

    char rest[] = { 'e', 'f', 0x00 };
    TEST_ASSERT_EQUAL(DEBUG_READER_ERROR_OK, debug_line_reader_read_buffer(rest, sizeof(rest)));
    TEST_ASSERT_EQUAL_STRING("ab\ncdef\n", g_out);
}

// ---------------------------------------------------------------------------
// Buffer-full behaviour (the ring corner cases)
// ---------------------------------------------------------------------------

void test_full_buffer_flushes_raw_and_recovers_on_next_eol(void)
{
    char big[DEBUG_LINE_READER_MAX_BUFFER_LENGTH];
    memset(big, 'X', sizeof(big)); // 128 bytes, no EOM

    TEST_ASSERT_EQUAL(DEBUG_READER_ERROR_READ_OK_FLUSHED,
                      debug_line_reader_read_buffer(big, sizeof(big)));
    TEST_ASSERT_EQUAL_UINT32((uint32_t)(128), (uint32_t)g_out_len);
    TEST_ASSERT_EQUAL_UINT8('X', g_out[0]);
    TEST_ASSERT_EQUAL_UINT8('X', g_out[127]);
    TEST_ASSERT_NULL(memchr(g_out, 0x0a, g_out_len)); // raw flush: no trailing newline

    // The ring must have been fully drained: a following EOL is written, not dropped.
    g_out_len = 0; g_out[0] = '\0';
    char eol = 0x00;
    TEST_ASSERT_EQUAL(DEBUG_READER_ERROR_OK, debug_line_reader_read_buffer(&eol, 1));
    TEST_ASSERT_EQUAL_STRING("\n", g_out);
}

void test_eol_as_128th_byte_completes_the_message(void)
{
    char big[DEBUG_LINE_READER_MAX_BUFFER_LENGTH - 1U];
    memset(big, 'Y', sizeof(big)); // 127 bytes
    TEST_ASSERT_EQUAL(DEBUG_READER_ERROR_READ_OK_NO_EOL,
                      debug_line_reader_read_buffer(big, sizeof(big)));

    char eol = 0x00;
    TEST_ASSERT_EQUAL(DEBUG_READER_ERROR_OK, debug_line_reader_read_buffer(&eol, 1));
    TEST_ASSERT_EQUAL_UINT32((uint32_t)(128), (uint32_t)g_out_len);
    TEST_ASSERT_EQUAL_UINT8('Y', g_out[0]);
    TEST_ASSERT_EQUAL_UINT8('\n', g_out[127]);
}

void test_overflow_and_complete_message_in_one_chunk_returns_ok(void)
{
    // 125 'Z' + EOL + 'P' + EOL = exactly one full chunk (128 bytes)
    char chunk[DEBUG_LINE_READER_MAX_BUFFER_LENGTH];
    memset(chunk, 'Z', 125);
    chunk[125] = 0x00;
    chunk[126] = 'P';
    chunk[127] = 0x00;

    TEST_ASSERT_EQUAL(DEBUG_READER_ERROR_OK,
                      debug_line_reader_read_buffer(chunk, sizeof(chunk)));
    TEST_ASSERT_EQUAL_UINT32((uint32_t)(128), (uint32_t)g_out_len);
    TEST_ASSERT_EQUAL_UINT8('Z', g_out[0]);
    TEST_ASSERT_EQUAL_UINT8('\n', g_out[125]);
    TEST_ASSERT_EQUAL_UINT8('P', g_out[126]);
    TEST_ASSERT_EQUAL_UINT8('\n', g_out[127]);
}

void test_ring_wraps_around_correctly(void)
{
    // Push more than one buffer's worth of data through the ring with EOMs.
    char chunk[64];
    memset(chunk, 'a', 63);
    chunk[63] = 0x00; // 63 'a' + EOL, twice -> write_cursor wraps past 128

    TEST_ASSERT_EQUAL(DEBUG_READER_ERROR_OK, debug_line_reader_read_buffer(chunk, sizeof(chunk)));
    TEST_ASSERT_EQUAL(DEBUG_READER_ERROR_OK, debug_line_reader_read_buffer(chunk, sizeof(chunk)));

    TEST_ASSERT_EQUAL_UINT32((uint32_t)(128), (uint32_t)g_out_len); // 2 * (63 'a' + '\n')
    for (size_t i = 0; i < 63; i++) TEST_ASSERT_EQUAL_UINT8('a', g_out[i]);
    TEST_ASSERT_EQUAL_UINT8('\n', g_out[63]);
    for (size_t i = 64; i < 127; i++) TEST_ASSERT_EQUAL_UINT8('a', g_out[i]);
    TEST_ASSERT_EQUAL_UINT8('\n', g_out[127]);
}

// ---------------------------------------------------------------------------
// flush_all: purge path (not used in normal operation)
// ---------------------------------------------------------------------------

void test_flush_all_drains_partial_with_warning_marker(void)
{
    char chunk[] = "partial"; // 7 bytes, no EOM
    TEST_ASSERT_EQUAL(DEBUG_READER_ERROR_READ_OK_NO_EOL,
                      debug_line_reader_read_buffer(chunk, 7));

    uint8_t n = debug_line_reader_flush_all(true);
    TEST_ASSERT_EQUAL_UINT8(7, n);
    TEST_ASSERT_EQUAL_STRING("partial[... Partial message]\n", g_out);
    TEST_ASSERT_NULL(memchr(g_out, 0, g_out_len)); // marker sent without its NUL
}

void test_flush_all_without_warn_emits_no_marker(void)
{
    char chunk[] = "partial";
    (void)debug_line_reader_read_buffer(chunk, 7);

    uint8_t n = debug_line_reader_flush_all(false);
    TEST_ASSERT_EQUAL_UINT8(7, n);
    TEST_ASSERT_EQUAL_STRING("partial", g_out);
}

void test_flush_all_adds_no_marker_when_tail_ends_with_newline(void)
{
    char chunk[] = { 'a', 'b', '\n' }; // literal newline, not an EOM: still pending
    TEST_ASSERT_EQUAL(DEBUG_READER_ERROR_READ_OK_NO_EOL,
                      debug_line_reader_read_buffer(chunk, sizeof(chunk)));

    uint8_t n = debug_line_reader_flush_all(true);
    TEST_ASSERT_EQUAL_UINT8(3, n);
    TEST_ASSERT_EQUAL_STRING("ab\n", g_out); // no "[... Partial message]" appended
}

void test_flush_all_on_empty_buffer_returns_zero_and_prints_nothing(void)
{
    uint8_t n = debug_line_reader_flush_all(true);
    TEST_ASSERT_EQUAL_UINT8(0, n);
    TEST_ASSERT_EQUAL_UINT32(0U, (uint32_t)g_out_len); // no output bytes
    TEST_ASSERT_EQUAL_INT(0, g_write_calls);            // and not even a zero-length write()
}

void test_flush_all_resets_internal_state(void)
{
    char chunk[] = { 'a', 'b', 0x00 };
    TEST_ASSERT_EQUAL(DEBUG_READER_ERROR_OK, debug_line_reader_read_buffer(chunk, sizeof(chunk)));
    TEST_ASSERT_EQUAL_STRING("ab\n", g_out);

    g_out_len = 0; g_out[0] = '\0';
    TEST_ASSERT_EQUAL_UINT8(0, debug_line_reader_flush_all(false)); // nothing pending

    char next[] = { 'z', 0x00 };
    TEST_ASSERT_EQUAL(DEBUG_READER_ERROR_OK, debug_line_reader_read_buffer(next, sizeof(next)));
    TEST_ASSERT_EQUAL_STRING("z\n", g_out);
}

int main(int argc, char* argv[])
{
    (void)argc;
    (void)argv;

    debug_reader_config_t cfg;
    cfg.print   = capture_print;
    cfg.println = capture_println;
    cfg.write   = capture_write;
    debug_line_reader_init(&cfg);

    UNITY_BEGIN();
    RUN_TEST(test_null_buffer_returns_arg);
    RUN_TEST(test_simple_message_on_eol_is_written_with_newline);
    RUN_TEST(test_etx_also_terminates_a_message);
    RUN_TEST(test_empty_message_emits_bare_newline);
    RUN_TEST(test_carriage_returns_are_swallowed);
    RUN_TEST(test_newline_is_preserved_for_multiline_payloads);
    RUN_TEST(test_no_eom_returns_no_eol_and_no_output);
    RUN_TEST(test_message_split_across_chunks_is_reassembled);
    RUN_TEST(test_several_messages_in_one_chunk_are_all_emitted);
    RUN_TEST(test_bytes_after_eom_stay_pending_for_the_next_message);
    RUN_TEST(test_full_buffer_flushes_raw_and_recovers_on_next_eol);
    RUN_TEST(test_eol_as_128th_byte_completes_the_message);
    RUN_TEST(test_overflow_and_complete_message_in_one_chunk_returns_ok);
    RUN_TEST(test_ring_wraps_around_correctly);
    RUN_TEST(test_flush_all_drains_partial_with_warning_marker);
    RUN_TEST(test_flush_all_without_warn_emits_no_marker);
    RUN_TEST(test_flush_all_adds_no_marker_when_tail_ends_with_newline);
    RUN_TEST(test_flush_all_on_empty_buffer_returns_zero_and_prints_nothing);
    RUN_TEST(test_flush_all_resets_internal_state);
    return UNITY_END();
}
