// Host unit tests for the sliding_window C module.
// Run on the PC with:  pio test -e native
// (excluded from the physical `pico` env via test_ignore in platformio.ini)

#include <unity.h>

#include <stdint.h>

#include "sliding_window.h"

void setUp(void) {}
void tearDown(void) {}

void test_default_state(void)
{
    sliding_window_t w;
    sliding_window_init(&w);

    TEST_ASSERT_EQUAL_UINT8(SLIDING_WINDOW_BUFFER_SIZE, w.size);
    TEST_ASSERT_EQUAL_UINT8(0, w.count);
    TEST_ASSERT_EQUAL_UINT8(0, w.index);
    TEST_ASSERT_EQUAL_UINT32(0, w.sum);
    for(uint16_t i = 0; i < SLIDING_WINDOW_BUFFER_SIZE; ++i)
    {
        TEST_ASSERT_EQUAL_UINT16(0, w.samples[i]);
    }
}

void test_smooth_fills_then_overwrites(void)
{
    sliding_window_t w; // default size = SLIDING_WINDOW_BUFFER_SIZE = 5
    sliding_window_init(&w);

    TEST_ASSERT_EQUAL_UINT16(10, sliding_window_smooth(&w, 10)); // {10}
    TEST_ASSERT_EQUAL_UINT16(15, sliding_window_smooth(&w, 20)); // {10,20}
    TEST_ASSERT_EQUAL_UINT16(20, sliding_window_smooth(&w, 30)); // {10,20,30}
    TEST_ASSERT_EQUAL_UINT16(25, sliding_window_smooth(&w, 40)); // {10,20,30,40}
    TEST_ASSERT_EQUAL_UINT16(30, sliding_window_smooth(&w, 50)); // {10..50} full, sum = 150
    TEST_ASSERT_EQUAL_UINT8(5, w.count);
    TEST_ASSERT_EQUAL_UINT32(150, w.sum);
    TEST_ASSERT_EQUAL_UINT16(40, sliding_window_smooth(&w, 60)); // evicts 10 -> {20..60}, sum = 200
    TEST_ASSERT_EQUAL_UINT32(200, w.sum);
    TEST_ASSERT_EQUAL_UINT16(50, sliding_window_smooth(&w, 70)); // evicts 20 -> {30..70}, sum = 250
    TEST_ASSERT_EQUAL_UINT32(250, w.sum);
}

void test_set_max_size_rejects_invalid(void)
{
    sliding_window_t w;
    sliding_window_init(&w);

    sliding_window_smooth(&w, 10);
    sliding_window_smooth(&w, 20); // count = 2, sum = 30

    TEST_ASSERT_FALSE(sliding_window_set_max_size(&w, 0));                                 // would break smooth()
    TEST_ASSERT_FALSE(sliding_window_set_max_size(&w, SLIDING_WINDOW_BUFFER_SIZE + 1));     // above max
    TEST_ASSERT_EQUAL_UINT8(SLIDING_WINDOW_BUFFER_SIZE, w.size);                            // unchanged
    TEST_ASSERT_EQUAL_UINT8(2, w.count);
    TEST_ASSERT_EQUAL_UINT32(30, w.sum);

    TEST_ASSERT_TRUE(sliding_window_set_max_size(&w, SLIDING_WINDOW_BUFFER_SIZE));          // same size: no-op
    TEST_ASSERT_EQUAL_UINT8(2, w.count);
    TEST_ASSERT_EQUAL_UINT32(30, w.sum);
}

void test_grow_keeps_data_and_output_undisturbed(void)
{
    sliding_window_t w;
    sliding_window_init(&w);

    TEST_ASSERT_TRUE(sliding_window_set_max_size(&w, 3));
    TEST_ASSERT_EQUAL_UINT16(10, sliding_window_smooth(&w, 10));
    TEST_ASSERT_EQUAL_UINT16(15, sliding_window_smooth(&w, 20));
    TEST_ASSERT_EQUAL_UINT16(20, sliding_window_smooth(&w, 30)); // {10,20,30} full at 3, sum = 60

    // grow 3 -> 5: samples, count and sum must be untouched
    TEST_ASSERT_TRUE(sliding_window_set_max_size(&w, 5));
    TEST_ASSERT_EQUAL_UINT8(5, w.size);
    TEST_ASSERT_EQUAL_UINT8(3, w.count);
    TEST_ASSERT_EQUAL_UINT32(60, w.sum);

    // the output continues exactly where it was: the window grows linearly...
    TEST_ASSERT_EQUAL_UINT16(25, sliding_window_smooth(&w, 40)); // {10,20,30,40}
    TEST_ASSERT_EQUAL_UINT16(30, sliding_window_smooth(&w, 50)); // {10..50} now full at 5
    // ...and only then starts overwriting the oldest
    TEST_ASSERT_EQUAL_UINT16(40, sliding_window_smooth(&w, 60)); // evicts 10 -> {20..60}
    TEST_ASSERT_EQUAL_UINT32(200, w.sum);
}

void test_shrink_keeps_newest_only(void)
{
    sliding_window_t w; // size 5
    sliding_window_init(&w);

    sliding_window_smooth(&w, 10);
    sliding_window_smooth(&w, 20);
    sliding_window_smooth(&w, 30);
    sliding_window_smooth(&w, 40);
    sliding_window_smooth(&w, 50); // full, sum = 150

    TEST_ASSERT_TRUE(sliding_window_set_max_size(&w, 2));
    TEST_ASSERT_EQUAL_UINT8(2, w.size);
    TEST_ASSERT_EQUAL_UINT8(2, w.count);
    TEST_ASSERT_EQUAL_UINT32(90, w.sum);         // discarded 10+20+30, kept {40,50}
    TEST_ASSERT_EQUAL_UINT16(40, w.samples[0]);  // oldest kept sample first after relayout
    TEST_ASSERT_EQUAL_UINT16(50, w.samples[1]);
    TEST_ASSERT_EQUAL_UINT8(0, w.index);         // full at new size -> next write evicts slot 0

    // full at the new size: the next push evicts the oldest kept sample
    TEST_ASSERT_EQUAL_UINT16(55, sliding_window_smooth(&w, 60)); // {50,60}, sum = 110
    TEST_ASSERT_EQUAL_UINT32(110, w.sum);
}

void test_shrink_partially_filled_window(void)
{
    sliding_window_t w; // size 5
    sliding_window_init(&w);

    sliding_window_smooth(&w, 10);
    sliding_window_smooth(&w, 20);
    sliding_window_smooth(&w, 30);
    sliding_window_smooth(&w, 40); // count = 4, sum = 100

    TEST_ASSERT_TRUE(sliding_window_set_max_size(&w, 2));
    TEST_ASSERT_EQUAL_UINT8(2, w.count);
    TEST_ASSERT_EQUAL_UINT32(70, w.sum); // kept {30,40}, discarded 10+20

    TEST_ASSERT_EQUAL_UINT16(45, sliding_window_smooth(&w, 50)); // full at 2 -> evicts 30 -> {40,50}, sum = 90
    TEST_ASSERT_EQUAL_UINT32(90, w.sum);
}

void test_shrink_to_one(void)
{
    sliding_window_t w;
    sliding_window_init(&w);

    sliding_window_smooth(&w, 10);
    sliding_window_smooth(&w, 20);
    sliding_window_smooth(&w, 30); // count = 3, sum = 60

    TEST_ASSERT_TRUE(sliding_window_set_max_size(&w, 1));
    TEST_ASSERT_EQUAL_UINT8(1, w.size);
    TEST_ASSERT_EQUAL_UINT8(1, w.count);
    TEST_ASSERT_EQUAL_UINT32(30, w.sum); // only the newest sample is kept

    TEST_ASSERT_EQUAL_UINT16(99, sliding_window_smooth(&w, 99)); // window of 1: output is the sample itself
    TEST_ASSERT_EQUAL_UINT32(99, w.sum);
}

void test_resize_empty_window(void)
{
    sliding_window_t w;
    sliding_window_init(&w);

    TEST_ASSERT_TRUE(sliding_window_set_max_size(&w, 2));
    TEST_ASSERT_EQUAL_UINT8(2, w.size);
    TEST_ASSERT_EQUAL_UINT8(0, w.count);
    TEST_ASSERT_EQUAL_UINT32(0, w.sum);

    TEST_ASSERT_EQUAL_UINT16(10, sliding_window_smooth(&w, 10));
    TEST_ASSERT_EQUAL_UINT16(15, sliding_window_smooth(&w, 20));
    TEST_ASSERT_EQUAL_UINT16(25, sliding_window_smooth(&w, 30)); // evicts 10 -> {20,30}
}

void test_resize_roundtrip(void)
{
    sliding_window_t w; // size 5
    sliding_window_init(&w);

    for(uint16_t i = 1; i <= 5; ++i)
    {
        sliding_window_smooth(&w, i * 10); // {10..50}, sum = 150
    }

    TEST_ASSERT_TRUE(sliding_window_set_max_size(&w, 4)); // keep {20,30,40,50}
    TEST_ASSERT_EQUAL_UINT8(4, w.size);
    TEST_ASSERT_EQUAL_UINT8(4, w.count);
    TEST_ASSERT_EQUAL_UINT32(140, w.sum);

    TEST_ASSERT_TRUE(sliding_window_set_max_size(&w, 5)); // grow back: all 4 samples kept, sum untouched
    TEST_ASSERT_EQUAL_UINT8(5, w.size);
    TEST_ASSERT_EQUAL_UINT8(4, w.count);
    TEST_ASSERT_EQUAL_UINT32(140, w.sum);

    TEST_ASSERT_EQUAL_UINT16(40, sliding_window_smooth(&w, 60)); // {20,30,40,50,60} -> sum 200, avg 40
    TEST_ASSERT_EQUAL_UINT32(200, w.sum);
}

void test_clear_resets_everything(void)
{
    sliding_window_t w;
    sliding_window_init(&w);

    sliding_window_smooth(&w, 10);
    sliding_window_smooth(&w, 20);
    sliding_window_set_max_size(&w, 2);
    sliding_window_smooth(&w, 30);

    sliding_window_init(&w); // init doubles as the clear/reset operation
    TEST_ASSERT_EQUAL_UINT8(SLIDING_WINDOW_BUFFER_SIZE, w.size);
    TEST_ASSERT_EQUAL_UINT8(0, w.count);
    TEST_ASSERT_EQUAL_UINT8(0, w.index);
    TEST_ASSERT_EQUAL_UINT32(0, w.sum);
    for(uint16_t i = 0; i < SLIDING_WINDOW_BUFFER_SIZE; ++i)
    {
        TEST_ASSERT_EQUAL_UINT16(0, w.samples[i]);
    }

    TEST_ASSERT_EQUAL_UINT16(7, sliding_window_smooth(&w, 7)); // works again from scratch
}

int main(int argc, char* argv[])
{
    (void)argc;
    (void)argv;

    UNITY_BEGIN();
    RUN_TEST(test_default_state);
    RUN_TEST(test_smooth_fills_then_overwrites);
    RUN_TEST(test_set_max_size_rejects_invalid);
    RUN_TEST(test_grow_keeps_data_and_output_undisturbed);
    RUN_TEST(test_shrink_keeps_newest_only);
    RUN_TEST(test_shrink_partially_filled_window);
    RUN_TEST(test_shrink_to_one);
    RUN_TEST(test_resize_empty_window);
    RUN_TEST(test_resize_roundtrip);
    RUN_TEST(test_clear_resets_everything);
    return UNITY_END();
}
