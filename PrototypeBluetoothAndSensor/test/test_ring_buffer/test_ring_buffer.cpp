// Host unit tests for the ring_buffer C module.
// Run on the PC with:  pio test -e native
// (excluded from the physical `pico` env via test_ignore in platformio.ini)
//
// Preconditions these tests rely on (same as the firmware):
//  - samples are pushed with monotonically increasing `index` (mod 65536)
//  - index-based lookups take the current index or a past index at most 65535
//    samples behind it; future indices and older wraps are outside the contract
//  - index-based lookups are only used while the buffer holds <= 65536 samples
//    (the real config is 7200 samples = 30 min @ 4 Hz, so there is a wide margin)

#include <unity.h>

#include <cstdint>

#include "ring_buffer.h"

// ---------------------------------------------------------------------------
// helpers
// ---------------------------------------------------------------------------

static ring_buffer_sample_t make_sample(uint16_t index, uint16_t tag)
{
    ring_buffer_sample_t s{};
    s.index = index;
    s.timestamp = tag;
    s.probe_1.corrected = tag;
    s.probe_1.unfiltered = tag;
    s.probe_2.corrected = tag;
    s.probe_2.unfiltered = tag;
    return s;
}

static ring_buffer_status_t push_sample(ring_buffer_t* const rb, const uint16_t index, const uint16_t tag)
{
    const ring_buffer_sample_t sample = make_sample(index, tag);
    return ring_buffer_push(rb, &sample);
}

void setUp(void) {}
void tearDown(void) {}

// ---------------------------------------------------------------------------
// tests
// ---------------------------------------------------------------------------

void test_empty_buffer(void)
{
    ring_buffer_sample_t storage[4];
    ring_buffer_t rb;
    ring_buffer_init(&rb, storage, 4);

    ring_buffer_sample_t* p = nullptr;
    ring_buffer_sample_t out{};
    ring_buffer_sample_t arr[4];
    ring_buffer_query_result_t res{arr, 0};

    TEST_ASSERT_TRUE(ring_buffer_is_empty(&rb));
    TEST_ASSERT_FALSE(ring_buffer_is_full(&rb));
    TEST_ASSERT_EQUAL_UINT32(RING_BUFFER_EMPTY, ring_buffer_get_current(&rb, &p));
    TEST_ASSERT_NULL(p); // untouched on empty
    TEST_ASSERT_EQUAL_UINT32(RING_BUFFER_EMPTY, ring_buffer_get_oldest(&rb, &p));
    TEST_ASSERT_NULL(p);
    TEST_ASSERT_EQUAL_UINT32(RING_BUFFER_EMPTY, ring_buffer_get_current_copy(&rb, &out));
    TEST_ASSERT_EQUAL_UINT32(RING_BUFFER_EMPTY, ring_buffer_get_oldest_copy(&rb, &out));
    TEST_ASSERT_EQUAL_UINT32(RING_BUFFER_EMPTY, ring_buffer_get_n_samples_from_ends(&rb, &res, 4, RB_QUERY_KIND_FROM_OLDEST));
    TEST_ASSERT_EQUAL_UINT32(0, res.num_samples);
    TEST_ASSERT_EQUAL_UINT32(RING_BUFFER_EMPTY, ring_buffer_get_samples_range_direction(&rb, &res, 0, 4, RB_QUERY_RANGE_FORWARD));
    TEST_ASSERT_EQUAL_UINT32(0, res.num_samples);
    TEST_ASSERT_EQUAL_UINT32(RING_BUFFER_EMPTY, ring_buffer_get_samples_from_indices_range(&rb, &res, 0, 3));
    TEST_ASSERT_EQUAL_UINT32(0, res.num_samples);
}

void test_null_and_zero_size_guards(void)
{
    ring_buffer_sample_t storage[4];
    ring_buffer_t rb;
    ring_buffer_init(&rb, storage, 4);
    TEST_ASSERT_EQUAL_UINT32(RING_BUFFER_OK, push_sample(&rb, 1, 1));

    ring_buffer_sample_t arr[4];
    ring_buffer_query_result_t nullArr{nullptr, 0};
    TEST_ASSERT_EQUAL_UINT32(RING_BUFFER_ERROR, ring_buffer_get_n_samples_from_ends(&rb, nullptr, 1, RB_QUERY_KIND_FROM_OLDEST));
    TEST_ASSERT_EQUAL_UINT32(RING_BUFFER_ERROR, ring_buffer_get_n_samples_from_ends(&rb, &nullArr, 1, RB_QUERY_KIND_FROM_OLDEST));
    TEST_ASSERT_EQUAL_UINT32(RING_BUFFER_ERROR, ring_buffer_get_samples_range_direction(&rb, nullptr, 0, 1, RB_QUERY_RANGE_FORWARD));
    TEST_ASSERT_EQUAL_UINT32(RING_BUFFER_ERROR, ring_buffer_get_samples_from_indices_range(&rb, nullptr, 0, 1));

    // invalid direction enum is rejected
    ring_buffer_query_result_t res{arr, 0};
    TEST_ASSERT_EQUAL_UINT32(RING_BUFFER_ERROR, ring_buffer_get_samples_range_direction(&rb, &res, 0, 1, (ring_buffer_query_range_direction_t)99));

    // size-0 buffer: push must not divide by zero
    ring_buffer_t rb0;
    ring_buffer_init(&rb0, nullptr, 0);
    TEST_ASSERT_EQUAL_UINT32(RING_BUFFER_UNINITIALISED, push_sample(&rb0, 1, 1));
    TEST_ASSERT_TRUE(ring_buffer_is_empty(&rb0));

    // A zero-initialized structure is rejected by push as uninitialised.
    ring_buffer_t uninitialised = {};
    TEST_ASSERT_EQUAL_UINT32(RING_BUFFER_UNINITIALISED, push_sample(&uninitialised, 1, 1));

    // clear() on a null buffer with zero=true is an error, without zeroing it is fine
    ring_buffer_t rbNull;
    ring_buffer_init(&rbNull, nullptr, 4);
    TEST_ASSERT_EQUAL_UINT32(RING_BUFFER_ERROR, ring_buffer_clear(&rbNull, true));
    TEST_ASSERT_EQUAL_UINT32(RING_BUFFER_OK, ring_buffer_clear(&rbNull, false));
}

void test_push_fill_and_overwrite(void)
{
    static ring_buffer_sample_t storage[5];
    ring_buffer_t rb;
    ring_buffer_init(&rb, storage, 5);

    for(uint16_t i = 1; i <= 5; ++i)
    {
        TEST_ASSERT_EQUAL_UINT32(RING_BUFFER_OK, push_sample(&rb, i, i * 10));
    }
    TEST_ASSERT_TRUE(ring_buffer_is_full(&rb));
    TEST_ASSERT_FALSE(ring_buffer_is_empty(&rb));
    TEST_ASSERT_EQUAL_UINT32(5, rb.count);

    ring_buffer_sample_t* cur = nullptr;
    ring_buffer_sample_t* old = nullptr;
    TEST_ASSERT_EQUAL_UINT32(RING_BUFFER_OK, ring_buffer_get_current(&rb, &cur));
    TEST_ASSERT_EQUAL_UINT16(5, cur->index);
    TEST_ASSERT_EQUAL_UINT32(RING_BUFFER_OK, ring_buffer_get_oldest(&rb, &old));
    TEST_ASSERT_EQUAL_UINT16(1, old->index);

    // 6th push overwrites the oldest (index 1), count must stay at size
    TEST_ASSERT_EQUAL_UINT32(RING_BUFFER_OK, push_sample(&rb, 6, 60));
    TEST_ASSERT_EQUAL_UINT32(5, rb.count);
    TEST_ASSERT_TRUE(ring_buffer_is_full(&rb));
    TEST_ASSERT_EQUAL_UINT32(RING_BUFFER_OK, ring_buffer_get_oldest(&rb, &old));
    TEST_ASSERT_EQUAL_UINT16(2, old->index);
    TEST_ASSERT_EQUAL_UINT32(RING_BUFFER_OK, ring_buffer_get_current(&rb, &cur));
    TEST_ASSERT_EQUAL_UINT16(6, cur->index);

    ring_buffer_sample_t oc{};
    TEST_ASSERT_EQUAL_UINT32(RING_BUFFER_OK, ring_buffer_get_current_copy(&rb, &oc));
    TEST_ASSERT_EQUAL_UINT16(6, oc.index);
    TEST_ASSERT_EQUAL_UINT16(60, oc.timestamp);
    TEST_ASSERT_EQUAL_UINT32(RING_BUFFER_OK, ring_buffer_get_oldest_copy(&rb, &oc));
    TEST_ASSERT_EQUAL_UINT16(2, oc.index);
    TEST_ASSERT_EQUAL_UINT16(20, oc.timestamp);
}

void test_get_n_samples_from_ends(void)
{
    static ring_buffer_sample_t storage[5];
    ring_buffer_t rb;
    ring_buffer_init(&rb, storage, 5);
    for(uint16_t i = 2; i <= 6; ++i) push_sample(&rb, i, i * 10); // stored: 2,3,4,5,6

    ring_buffer_sample_t arr[5];
    ring_buffer_query_result_t res{arr, 0};

    // RB_QUERY_KIND_FROM_OLDEST: chronological order
    TEST_ASSERT_EQUAL_UINT32(RING_BUFFER_OK, ring_buffer_get_n_samples_from_ends(&rb, &res, 3, RB_QUERY_KIND_FROM_OLDEST));
    TEST_ASSERT_EQUAL_UINT32(3, res.num_samples);
    TEST_ASSERT_EQUAL_UINT16(2, arr[0].index);
    TEST_ASSERT_EQUAL_UINT16(3, arr[1].index);
    TEST_ASSERT_EQUAL_UINT16(4, arr[2].index);

    // RB_QUERY_KIND_FROM_RECENT: reverse chronological order (counting backwards from the newest)
    TEST_ASSERT_EQUAL_UINT32(RING_BUFFER_OK, ring_buffer_get_n_samples_from_ends(&rb, &res, 3, RB_QUERY_KIND_FROM_RECENT));
    TEST_ASSERT_EQUAL_UINT32(3, res.num_samples);
    TEST_ASSERT_EQUAL_UINT16(6, arr[0].index);
    TEST_ASSERT_EQUAL_UINT16(5, arr[1].index);
    TEST_ASSERT_EQUAL_UINT16(4, arr[2].index);

    // asking for more than stored is capped at count
    TEST_ASSERT_EQUAL_UINT32(RING_BUFFER_OK, ring_buffer_get_n_samples_from_ends(&rb, &res, 10, RB_QUERY_KIND_FROM_OLDEST));
    TEST_ASSERT_EQUAL_UINT32(5, res.num_samples);
    TEST_ASSERT_EQUAL_UINT16(6, arr[4].index);

    // partial fill: size 10, only 4 samples pushed
    static ring_buffer_sample_t storage2[10];
    ring_buffer_t rb2;
    ring_buffer_init(&rb2, storage2, 10);
    for(uint16_t i = 10; i <= 13; ++i) push_sample(&rb2, i, i);
    ring_buffer_sample_t arr2[10];
    ring_buffer_query_result_t res2{arr2, 0};
    TEST_ASSERT_EQUAL_UINT32(RING_BUFFER_OK, ring_buffer_get_n_samples_from_ends(&rb2, &res2, 10, RB_QUERY_KIND_FROM_OLDEST));
    TEST_ASSERT_EQUAL_UINT32(4, res2.num_samples);
    TEST_ASSERT_EQUAL_UINT16(10, arr2[0].index);
    TEST_ASSERT_EQUAL_UINT16(13, arr2[3].index);
    TEST_ASSERT_EQUAL_UINT32(RING_BUFFER_OK, ring_buffer_get_n_samples_from_ends(&rb2, &res2, 2, RB_QUERY_KIND_FROM_RECENT));
    TEST_ASSERT_EQUAL_UINT32(2, res2.num_samples);
    TEST_ASSERT_EQUAL_UINT16(13, arr2[0].index);
    TEST_ASSERT_EQUAL_UINT16(12, arr2[1].index);
}

void test_samples_range_direction(void)
{
    static ring_buffer_sample_t storage[5];
    ring_buffer_t rb;
    ring_buffer_init(&rb, storage, 5);
    for(uint16_t i = 2; i <= 6; ++i) push_sample(&rb, i, i); // stored: 2..6, current index 6

    ring_buffer_sample_t arr[5];
    ring_buffer_query_result_t res{arr, 0};

    // FORWARD from index 4: 4,5,6 then stops at the newest
    TEST_ASSERT_EQUAL_UINT32(RING_BUFFER_OK, ring_buffer_get_samples_range_direction(&rb, &res, 4, 10, RB_QUERY_RANGE_FORWARD));
    TEST_ASSERT_EQUAL_UINT32(3, res.num_samples);
    TEST_ASSERT_EQUAL_UINT16(4, arr[0].index);
    TEST_ASSERT_EQUAL_UINT16(5, arr[1].index);
    TEST_ASSERT_EQUAL_UINT16(6, arr[2].index);

    // BACKWARD from index 4: 4,3,2 then stops at the oldest
    TEST_ASSERT_EQUAL_UINT32(RING_BUFFER_OK, ring_buffer_get_samples_range_direction(&rb, &res, 4, 10, RB_QUERY_RANGE_BACKWARD));
    TEST_ASSERT_EQUAL_UINT32(3, res.num_samples);
    TEST_ASSERT_EQUAL_UINT16(4, arr[0].index);
    TEST_ASSERT_EQUAL_UINT16(3, arr[1].index);
    TEST_ASSERT_EQUAL_UINT16(2, arr[2].index);

    // starting at the newest, FORWARD can only return that one sample
    TEST_ASSERT_EQUAL_UINT32(RING_BUFFER_OK, ring_buffer_get_samples_range_direction(&rb, &res, 6, 5, RB_QUERY_RANGE_FORWARD));
    TEST_ASSERT_EQUAL_UINT32(1, res.num_samples);
    TEST_ASSERT_EQUAL_UINT16(6, arr[0].index);

    // start_index older than everything stored -> clamped to the oldest; FORWARD reads all chronologically
    TEST_ASSERT_EQUAL_UINT32(RING_BUFFER_OK, ring_buffer_get_samples_range_direction(&rb, &res, 0, 10, RB_QUERY_RANGE_FORWARD));
    TEST_ASSERT_EQUAL_UINT32(5, res.num_samples);
    TEST_ASSERT_EQUAL_UINT16(2, arr[0].index);
    TEST_ASSERT_EQUAL_UINT16(6, arr[4].index);

    // ...and BACKWARD from there can only return that one sample
    TEST_ASSERT_EQUAL_UINT32(RING_BUFFER_OK, ring_buffer_get_samples_range_direction(&rb, &res, 0, 10, RB_QUERY_RANGE_BACKWARD));
    TEST_ASSERT_EQUAL_UINT32(1, res.num_samples);
    TEST_ASSERT_EQUAL_UINT16(2, arr[0].index);
}

void test_samples_from_indices_range(void)
{
    static ring_buffer_sample_t storage[5];
    ring_buffer_t rb;
    ring_buffer_init(&rb, storage, 5);
    for(uint16_t i = 2; i <= 6; ++i) push_sample(&rb, i, i); // stored: 2..6

    ring_buffer_sample_t arr[5];
    ring_buffer_query_result_t res{arr, 0};

    TEST_ASSERT_EQUAL_UINT32(RING_BUFFER_OK, ring_buffer_get_samples_from_indices_range(&rb, &res, 3, 5));
    TEST_ASSERT_EQUAL_UINT32(3, res.num_samples);
    TEST_ASSERT_EQUAL_UINT16(3, arr[0].index);
    TEST_ASSERT_EQUAL_UINT16(4, arr[1].index);
    TEST_ASSERT_EQUAL_UINT16(5, arr[2].index);

    // full stored range
    TEST_ASSERT_EQUAL_UINT32(RING_BUFFER_OK, ring_buffer_get_samples_from_indices_range(&rb, &res, 2, 6));
    TEST_ASSERT_EQUAL_UINT32(5, res.num_samples);
    TEST_ASSERT_EQUAL_UINT16(6, arr[4].index);

    // range starting before the oldest stored -> capped at the oldest
    TEST_ASSERT_EQUAL_UINT32(RING_BUFFER_OK, ring_buffer_get_samples_from_indices_range(&rb, &res, 1, 6));
    TEST_ASSERT_EQUAL_UINT32(5, res.num_samples);
    TEST_ASSERT_EQUAL_UINT16(2, arr[0].index);

    // single index (inclusive range)
    TEST_ASSERT_EQUAL_UINT32(RING_BUFFER_OK, ring_buffer_get_samples_from_indices_range(&rb, &res, 4, 4));
    TEST_ASSERT_EQUAL_UINT32(1, res.num_samples);
    TEST_ASSERT_EQUAL_UINT16(4, arr[0].index);
}

void test_index_wraparound_16bit(void)
{
    static ring_buffer_sample_t storage[8];
    ring_buffer_t rb;
    ring_buffer_init(&rb, storage, 8);
    // sample indices wrap around 16 bits: 65534, 65535, 0, 1, 2
    push_sample(&rb, 65534, 1);
    push_sample(&rb, 65535, 2);
    push_sample(&rb, 0, 3);
    push_sample(&rb, 1, 4);
    push_sample(&rb, 2, 5);

    ring_buffer_sample_t* cur = nullptr;
    ring_buffer_sample_t* old = nullptr;
    TEST_ASSERT_EQUAL_UINT32(RING_BUFFER_OK, ring_buffer_get_current(&rb, &cur));
    TEST_ASSERT_EQUAL_UINT16(2, cur->index);
    TEST_ASSERT_EQUAL_UINT32(RING_BUFFER_OK, ring_buffer_get_oldest(&rb, &old));
    TEST_ASSERT_EQUAL_UINT16(65534, old->index);

    ring_buffer_sample_t arr[8];
    ring_buffer_query_result_t res{arr, 0};

    // range crossing the 16-bit wrap: 65535..1 => 65535, 0, 1
    TEST_ASSERT_EQUAL_UINT32(RING_BUFFER_OK, ring_buffer_get_samples_from_indices_range(&rb, &res, 65535, 1));
    TEST_ASSERT_EQUAL_UINT32(3, res.num_samples);
    TEST_ASSERT_EQUAL_UINT16(65535, arr[0].index);
    TEST_ASSERT_EQUAL_UINT16(0, arr[1].index);
    TEST_ASSERT_EQUAL_UINT16(1, arr[2].index);

    // BACKWARD from index 0: 0, 65535, 65534
    TEST_ASSERT_EQUAL_UINT32(RING_BUFFER_OK, ring_buffer_get_samples_range_direction(&rb, &res, 0, 5, RB_QUERY_RANGE_BACKWARD));
    TEST_ASSERT_EQUAL_UINT32(3, res.num_samples);
    TEST_ASSERT_EQUAL_UINT16(0, arr[0].index);
    TEST_ASSERT_EQUAL_UINT16(65535, arr[1].index);
    TEST_ASSERT_EQUAL_UINT16(65534, arr[2].index);

    // FORWARD from 65534 across the wrap: 65534, 65535, 0, 1, 2
    TEST_ASSERT_EQUAL_UINT32(RING_BUFFER_OK, ring_buffer_get_samples_range_direction(&rb, &res, 65534, 8, RB_QUERY_RANGE_FORWARD));
    TEST_ASSERT_EQUAL_UINT32(5, res.num_samples);
    TEST_ASSERT_EQUAL_UINT16(65534, arr[0].index);
    TEST_ASSERT_EQUAL_UINT16(65535, arr[1].index);
    TEST_ASSERT_EQUAL_UINT16(0, arr[2].index);
    TEST_ASSERT_EQUAL_UINT16(1, arr[3].index);
    TEST_ASSERT_EQUAL_UINT16(2, arr[4].index);
}

void test_clear(void)
{
    static ring_buffer_sample_t storage[4];
    ring_buffer_t rb;
    ring_buffer_init(&rb, storage, 4);
    push_sample(&rb, 1, 0xAA);
    push_sample(&rb, 2, 0xBB);

    TEST_ASSERT_EQUAL_UINT32(RING_BUFFER_OK, ring_buffer_clear(&rb, false));
    TEST_ASSERT_TRUE(ring_buffer_is_empty(&rb));
    TEST_ASSERT_EQUAL_UINT32(0, rb.count);
    TEST_ASSERT_EQUAL_UINT32(0, rb.current);

    TEST_ASSERT_EQUAL_UINT32(RING_BUFFER_OK, ring_buffer_clear(&rb, true));
    TEST_ASSERT_EQUAL_UINT16(0, storage[1].timestamp); // zeroed in RAM
    TEST_ASSERT_EQUAL_UINT16(0, storage[2].timestamp);
}

// The ring buffer must behave identically whatever its size: 30 samples or 200000.
// The same scenario (partial fill, full fill, overflow by 10) is replayed at each
// size. Index-based lookups are only checked for sizes <= 65536 because the sample
// index is a 16-bit field (at the real 7200-sample size there is a 9x margin).
static void check_same_scenario_at_size(uint32_t size, bool check_index_queries)
{
    static ring_buffer_sample_t storage[200000]; // 200000 * 12 bytes = 2.4 MB, host only
    ring_buffer_t rb;
    ring_buffer_init(&rb, storage, size);

    // partial fill: only 5 samples stored so far
    for(uint16_t i = 0; i < 5; ++i)
    {
        TEST_ASSERT_EQUAL_UINT32(RING_BUFFER_OK, push_sample(&rb, i, i));
    }
    ring_buffer_sample_t arr[8];
    ring_buffer_query_result_t res{arr, 0};
    TEST_ASSERT_EQUAL_UINT32(RING_BUFFER_OK, ring_buffer_get_n_samples_from_ends(&rb, &res, 10, RB_QUERY_KIND_FROM_OLDEST));
    TEST_ASSERT_EQUAL_UINT32(5, res.num_samples);
    TEST_ASSERT_EQUAL_UINT16(0, arr[0].index);
    TEST_ASSERT_EQUAL_UINT16(4, arr[4].index);

    // fill completely, then overflow by 10
    const uint32_t total = size + 10;
    uint32_t push_errors = 0;
    for(uint32_t i = 5; i < total; ++i)
    {
        if(push_sample(&rb, (uint16_t)i, (uint16_t)i) != RING_BUFFER_OK) ++push_errors;
    }
    TEST_ASSERT_EQUAL_UINT32(0, push_errors);
    TEST_ASSERT_TRUE(ring_buffer_is_full(&rb));
    TEST_ASSERT_EQUAL_UINT32(size, rb.count);

    // oldest remaining sample is push #10, newest is the last push
    ring_buffer_sample_t* cur = nullptr;
    ring_buffer_sample_t* old = nullptr;
    TEST_ASSERT_EQUAL_UINT32(RING_BUFFER_OK, ring_buffer_get_current(&rb, &cur));
    TEST_ASSERT_EQUAL_UINT16((uint16_t)(total - 1), cur->index);
    TEST_ASSERT_EQUAL_UINT32(RING_BUFFER_OK, ring_buffer_get_oldest(&rb, &old));
    TEST_ASSERT_EQUAL_UINT16(10, old->index);

    TEST_ASSERT_EQUAL_UINT32(RING_BUFFER_OK, ring_buffer_get_n_samples_from_ends(&rb, &res, 3, RB_QUERY_KIND_FROM_OLDEST));
    TEST_ASSERT_EQUAL_UINT32(3, res.num_samples);
    TEST_ASSERT_EQUAL_UINT16(10, arr[0].index);
    TEST_ASSERT_EQUAL_UINT16(11, arr[1].index);
    TEST_ASSERT_EQUAL_UINT16(12, arr[2].index);

    TEST_ASSERT_EQUAL_UINT32(RING_BUFFER_OK, ring_buffer_get_n_samples_from_ends(&rb, &res, 3, RB_QUERY_KIND_FROM_RECENT));
    TEST_ASSERT_EQUAL_UINT32(3, res.num_samples);
    TEST_ASSERT_EQUAL_UINT16((uint16_t)(total - 1), arr[0].index);
    TEST_ASSERT_EQUAL_UINT16((uint16_t)(total - 2), arr[1].index);
    TEST_ASSERT_EQUAL_UINT16((uint16_t)(total - 3), arr[2].index);

    if(check_index_queries)
    {
        // inclusive index range at the very start of the stored window
        TEST_ASSERT_EQUAL_UINT32(RING_BUFFER_OK, ring_buffer_get_samples_from_indices_range(&rb, &res, 10, 12));
        TEST_ASSERT_EQUAL_UINT32(3, res.num_samples);
        TEST_ASSERT_EQUAL_UINT16(10, arr[0].index);
        TEST_ASSERT_EQUAL_UINT16(12, arr[2].index);

        // FORWARD from the newest can only return the newest itself
        TEST_ASSERT_EQUAL_UINT32(RING_BUFFER_OK, ring_buffer_get_samples_range_direction(&rb, &res, (uint16_t)(total - 1), 5, RB_QUERY_RANGE_FORWARD));
        TEST_ASSERT_EQUAL_UINT32(1, res.num_samples);
        TEST_ASSERT_EQUAL_UINT16((uint16_t)(total - 1), arr[0].index);

        // BACKWARD from the newest walks towards older samples
        TEST_ASSERT_EQUAL_UINT32(RING_BUFFER_OK, ring_buffer_get_samples_range_direction(&rb, &res, (uint16_t)(total - 1), 4, RB_QUERY_RANGE_BACKWARD));
        TEST_ASSERT_EQUAL_UINT32(4, res.num_samples);
        TEST_ASSERT_EQUAL_UINT16((uint16_t)(total - 1), arr[0].index);
        TEST_ASSERT_EQUAL_UINT16((uint16_t)(total - 4), arr[3].index);
    }
}

void test_same_behavior_at_any_size(void)
{
    check_same_scenario_at_size(30, true);
    check_same_scenario_at_size(7200, true);    // the real config: 30 min @ 4 Hz
    check_same_scenario_at_size(200000, false); // position-based ops only (16-bit index limit)
}

int main(int argc, char* argv[])
{
    (void)argc;
    (void)argv;

    UNITY_BEGIN();
    RUN_TEST(test_empty_buffer);
    RUN_TEST(test_null_and_zero_size_guards);
    RUN_TEST(test_push_fill_and_overwrite);
    RUN_TEST(test_get_n_samples_from_ends);
    RUN_TEST(test_samples_range_direction);
    RUN_TEST(test_samples_from_indices_range);
    RUN_TEST(test_index_wraparound_16bit);
    RUN_TEST(test_clear);
    RUN_TEST(test_same_behavior_at_any_size);
    return UNITY_END();
}
