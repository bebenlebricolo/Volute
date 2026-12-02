// Host unit tests for the SlidingWindow library.
// Run on the PC with:  pio test -e native
// (excluded from the physical `pico` env via test_ignore in platformio.ini)

#include <unity.h>

#include <stdint.h>

#include "sliding_window.h"

void setUp(void) {}
void tearDown(void) {}

void test_default_state(void)
{
    SlidingWindow w;
    TEST_ASSERT_EQUAL_UINT8(SLIDING_WINDOW_BUFFER_SIZE, w.size);
    TEST_ASSERT_EQUAL_UINT8(0, w.count);
    TEST_ASSERT_EQUAL_UINT8(0, w.index);
    TEST_ASSERT_EQUAL_UINT32(0, w.sum);
    for (uint16_t i = 0; i < SLIDING_WINDOW_BUFFER_SIZE; ++i)
    {
        TEST_ASSERT_EQUAL_UINT16(0, w.samples[i]);
    }
}

void test_smooth_fills_then_overwrites(void)
{
    SlidingWindow w; // default size = SLIDING_WINDOW_BUFFER_SIZE = 5
    TEST_ASSERT_EQUAL_UINT16(10, w.smooth(10)); // {10}
    TEST_ASSERT_EQUAL_UINT16(15, w.smooth(20)); // {10,20}
    TEST_ASSERT_EQUAL_UINT16(20, w.smooth(30)); // {10,20,30}
    TEST_ASSERT_EQUAL_UINT16(25, w.smooth(40)); // {10,20,30,40}
    TEST_ASSERT_EQUAL_UINT16(30, w.smooth(50)); // {10..50} full, sum = 150
    TEST_ASSERT_EQUAL_UINT8(5, w.count);
    TEST_ASSERT_EQUAL_UINT32(150, w.sum);
    TEST_ASSERT_EQUAL_UINT16(40, w.smooth(60)); // evicts 10 -> {20..60}, sum = 200
    TEST_ASSERT_EQUAL_UINT32(200, w.sum);
    TEST_ASSERT_EQUAL_UINT16(50, w.smooth(70)); // evicts 20 -> {30..70}, sum = 250
    TEST_ASSERT_EQUAL_UINT32(250, w.sum);
}

void test_set_max_size_rejects_invalid(void)
{
    SlidingWindow w;
    w.smooth(10);
    w.smooth(20); // count = 2, sum = 30

    TEST_ASSERT_FALSE(w.set_max_size(0));                            // would break smooth()
    TEST_ASSERT_FALSE(w.set_max_size(SLIDING_WINDOW_BUFFER_SIZE + 1)); // above max
    TEST_ASSERT_EQUAL_UINT8(SLIDING_WINDOW_BUFFER_SIZE, w.size);    // unchanged
    TEST_ASSERT_EQUAL_UINT8(2, w.count);
    TEST_ASSERT_EQUAL_UINT32(30, w.sum);

    TEST_ASSERT_TRUE(w.set_max_size(SLIDING_WINDOW_BUFFER_SIZE)); // same size: no-op
    TEST_ASSERT_EQUAL_UINT8(2, w.count);
    TEST_ASSERT_EQUAL_UINT32(30, w.sum);
}

void test_grow_keeps_data_and_output_undisturbed(void)
{
    SlidingWindow w;
    TEST_ASSERT_TRUE(w.set_max_size(3));
    TEST_ASSERT_EQUAL_UINT16(10, w.smooth(10));
    TEST_ASSERT_EQUAL_UINT16(15, w.smooth(20));
    TEST_ASSERT_EQUAL_UINT16(20, w.smooth(30)); // {10,20,30} full at 3, sum = 60

    // grow 3 -> 5: samples, count and sum must be untouched
    TEST_ASSERT_TRUE(w.set_max_size(5));
    TEST_ASSERT_EQUAL_UINT8(5, w.size);
    TEST_ASSERT_EQUAL_UINT8(3, w.count);
    TEST_ASSERT_EQUAL_UINT32(60, w.sum);

    // the output continues exactly where it was: the window grows linearly...
    TEST_ASSERT_EQUAL_UINT16(25, w.smooth(40)); // {10,20,30,40}
    TEST_ASSERT_EQUAL_UINT16(30, w.smooth(50)); // {10..50} now full at 5
    // ...and only then starts overwriting the oldest
    TEST_ASSERT_EQUAL_UINT16(40, w.smooth(60)); // evicts 10 -> {20..60}
    TEST_ASSERT_EQUAL_UINT32(200, w.sum);
}

void test_shrink_keeps_newest_only(void)
{
    SlidingWindow w; // size 5
    w.smooth(10);
    w.smooth(20);
    w.smooth(30);
    w.smooth(40);
    w.smooth(50); // full, sum = 150

    TEST_ASSERT_TRUE(w.set_max_size(2));
    TEST_ASSERT_EQUAL_UINT8(2, w.size);
    TEST_ASSERT_EQUAL_UINT8(2, w.count);
    TEST_ASSERT_EQUAL_UINT32(90, w.sum);        // discarded 10+20+30, kept {40,50}
    TEST_ASSERT_EQUAL_UINT16(40, w.samples[0]); // oldest kept sample first after relayout
    TEST_ASSERT_EQUAL_UINT16(50, w.samples[1]);
    TEST_ASSERT_EQUAL_UINT8(0, w.index);        // full at new size -> next write evicts slot 0

    // full at the new size: the next push evicts the oldest kept sample
    TEST_ASSERT_EQUAL_UINT16(55, w.smooth(60)); // {50,60}, sum = 110
    TEST_ASSERT_EQUAL_UINT32(110, w.sum);
}

void test_shrink_partially_filled_window(void)
{
    SlidingWindow w; // size 5
    w.smooth(10);
    w.smooth(20);
    w.smooth(30);
    w.smooth(40); // count = 4, sum = 100

    TEST_ASSERT_TRUE(w.set_max_size(2));
    TEST_ASSERT_EQUAL_UINT8(2, w.count);
    TEST_ASSERT_EQUAL_UINT32(70, w.sum); // kept {30,40}, discarded 10+20

    TEST_ASSERT_EQUAL_UINT16(45, w.smooth(50)); // full at 2 -> evicts 30 -> {40,50}, sum = 90
    TEST_ASSERT_EQUAL_UINT32(90, w.sum);
}

void test_shrink_to_one(void)
{
    SlidingWindow w;
    w.smooth(10);
    w.smooth(20);
    w.smooth(30); // count = 3, sum = 60

    TEST_ASSERT_TRUE(w.set_max_size(1));
    TEST_ASSERT_EQUAL_UINT8(1, w.size);
    TEST_ASSERT_EQUAL_UINT8(1, w.count);
    TEST_ASSERT_EQUAL_UINT32(30, w.sum); // only the newest sample is kept

    TEST_ASSERT_EQUAL_UINT16(99, w.smooth(99)); // window of 1: output is the sample itself
    TEST_ASSERT_EQUAL_UINT32(99, w.sum);
}

void test_resize_empty_window(void)
{
    SlidingWindow w;
    TEST_ASSERT_TRUE(w.set_max_size(2));
    TEST_ASSERT_EQUAL_UINT8(2, w.size);
    TEST_ASSERT_EQUAL_UINT8(0, w.count);
    TEST_ASSERT_EQUAL_UINT32(0, w.sum);

    TEST_ASSERT_EQUAL_UINT16(10, w.smooth(10));
    TEST_ASSERT_EQUAL_UINT16(15, w.smooth(20));
    TEST_ASSERT_EQUAL_UINT16(25, w.smooth(30)); // evicts 10 -> {20,30}
}

void test_resize_roundtrip(void)
{
    SlidingWindow w; // size 5
    for (uint16_t i = 1; i <= 5; ++i)
    {
        w.smooth(i * 10); // {10..50}, sum = 150
    }

    TEST_ASSERT_TRUE(w.set_max_size(4)); // keep {20,30,40,50}
    TEST_ASSERT_EQUAL_UINT8(4, w.size);
    TEST_ASSERT_EQUAL_UINT8(4, w.count);
    TEST_ASSERT_EQUAL_UINT32(140, w.sum);

    TEST_ASSERT_TRUE(w.set_max_size(5)); // grow back: all 4 samples kept, sum untouched
    TEST_ASSERT_EQUAL_UINT8(5, w.size);
    TEST_ASSERT_EQUAL_UINT8(4, w.count);
    TEST_ASSERT_EQUAL_UINT32(140, w.sum);

    TEST_ASSERT_EQUAL_UINT16(40, w.smooth(60)); // {20,30,40,50,60} -> sum 200, avg 40
    TEST_ASSERT_EQUAL_UINT32(200, w.sum);
}

void test_clear_resets_everything(void)
{
    SlidingWindow w;
    w.smooth(10);
    w.smooth(20);
    w.set_max_size(2);
    w.smooth(30);

    w.clear();
    TEST_ASSERT_EQUAL_UINT8(SLIDING_WINDOW_BUFFER_SIZE, w.size);
    TEST_ASSERT_EQUAL_UINT8(0, w.count);
    TEST_ASSERT_EQUAL_UINT8(0, w.index);
    TEST_ASSERT_EQUAL_UINT32(0, w.sum);
    for (uint16_t i = 0; i < SLIDING_WINDOW_BUFFER_SIZE; ++i)
    {
        TEST_ASSERT_EQUAL_UINT16(0, w.samples[i]);
    }

    TEST_ASSERT_EQUAL_UINT16(7, w.smooth(7)); // works again from scratch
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
