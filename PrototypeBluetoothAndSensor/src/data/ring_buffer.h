#ifndef RING_BUFFER_HEADER
#define RING_BUFFER_HEADER

#ifdef __cplusplus
extern "C" {
#endif

#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#include "temperature_sample.h"

/**
 * @brief used to drive the range querying mechanism, where we can choose to read N samples from the oldest value,
 * N samples from the most recent value (counting backwards).
 */
typedef enum
{
    RB_QUERY_KIND_FROM_OLDEST, // Used to select N samples starting from the oldest sample in the ring buffer (the one that will be
                               // overwritten next).
    RB_QUERY_KIND_FROM_RECENT  // Used to select N samples starting from the most recent sample in the ring buffer (the one that was added
                               // last).
} rb_query_kind_t;

/**
 * @brief Variant of the rb_query_kind_t enum that allows to specify the direction in which to read the samples (forward or backward).
 */
typedef enum
{
    RB_QUERY_RANGE_FORWARD,  // Used to select N samples counting forward from the starting sample (towards newer samples).
    RB_QUERY_RANGE_BACKWARD, // Used to select N samples counting backward from the starting sample (towards older samples).
} ring_buffer_query_range_direction_t;

/**
 * @brief encodes the ring buffer handler status
 */
typedef enum
{
    RING_BUFFER_OK = 0,         // All good
    RING_BUFFER_UNINITIALISED,  // Returned by push when no usable storage is configured (NULL buffer or zero size).
    RING_BUFFER_EMPTY,          // Returned when we try to fetch some data on an empty buffer
    RING_BUFFER_FULL,           // Reserved for full-state reporting; push overwrites the oldest sample when full.
    RING_BUFFER_ERROR,          // Unsupported error mode, something bad happened ?
} ring_buffer_status_t;

/**
 * @brief Result structure for ring buffer queries, holds the status of the query and the number of samples returned.
 */
typedef struct
{
    ring_buffer_sample_t* query_samples; // pointer to the array of samples returned by the query (may be NULL if no samples were returned)
    uint32_t num_samples;                // number of samples returned in the query (may be less than requested if the buffer has fewer samples)
} ring_buffer_query_result_t;

/**
 * @brief Implements a non-owning ring buffer for storing temperature samples in a circular manner.
 * This structure does not manage memory allocation for the buffer itself; it expects a pre-allocated array of ring_buffer_sample_t
 * (e.g. `ring_buffer_sample_t storage[7200]; ring_buffer_t rb; ring_buffer_init(&rb, storage, 7200);`).
 * The buffer is designed to hold a fixed number of samples, and when full, it will overwrite the oldest samples with new ones.
 *
 * @note Concurrency contract: this structure is only safe under cooperative use — a single execution
 * context (no ISRs, no RTOS threads) may touch it. It deliberately uses no synchronization primitives.
 */
typedef struct
{
    ring_buffer_sample_t* buffer; // Pointer to the ring buffer array
    uint32_t size;                // Size of the ring buffer (number of samples)
    uint32_t current;             // Index of the current sample (top of the buffer)
    uint32_t count;               // Number of samples currently in the buffer
} ring_buffer_t;

/**
 * @brief Initializes a ring buffer instance with a pre-allocated sample array.
 * The buffer memory is not owned by the ring buffer: it must outlive the ring_buffer_t instance.
 * @param rb      Pointer to the ring buffer instance to initialize.
 * @param buf     Pointer to the pre-allocated sample array.
 * @param buf_size Number of samples the array can hold.
 */
void ring_buffer_init(ring_buffer_t* const rb, ring_buffer_sample_t* const buf, const uint32_t buf_size);

/**
 * @brief Checks if the ring buffer is full.
 * Note: buffers with an effective size of 0 are unsupported: at 0, they are more empty than they are full (arguably...!)
 * @return true if the buffer is full, false otherwise.
 */
bool ring_buffer_is_full(const ring_buffer_t* const rb);

/**
 * @brief Checks if the ring buffer is empty.
 * @return true if the buffer is empty, false otherwise.
 */
bool ring_buffer_is_empty(const ring_buffer_t* const rb);

/**
 * @brief Clears the ring buffer.
 * @param zero If true, zeros out the buffer memory.
 * @note this function won't deallocate the buffer memory, it will just reset the current index and count.
 * Also, note that the buffer pointer is not owned by this structure, so it won't be freed or deleted.
 */
ring_buffer_status_t ring_buffer_clear(ring_buffer_t* const rb, bool zero);

/**
 * @brief Pushes a new sample into the ring buffer (data is copied into the buffer, not "moved").
 * @param sample Pointer to the sample to be added to the buffer.
 * @note If the buffer is full, this will overwrite the oldest sample.
 */
ring_buffer_status_t ring_buffer_push(ring_buffer_t* const rb, const ring_buffer_sample_t* const sample);

/**
 * @brief Get the current object (the most recently added sample) in the ring buffer.
 * Note that the queried pointer is actual live data that might be modified by another push.
 * Consider this data short lived and copy it if you want to hold it for an unknown amount of time.
 * Alternatively, consider using the get_current_copy function to get a copy of the current sample instead of a pointer to it.
 *
 * @param sample Pointer to a pointer that will be set to the current sample in the buffer.
 * @note If the buffer is empty, the sample pointer will not be modified.
 */
ring_buffer_status_t ring_buffer_get_current(const ring_buffer_t* const rb, ring_buffer_sample_t** const sample);

/**
 * @brief Variant of the get_current function that returns a copy of the current sample instead of a pointer to it.
 * This allows to hold the data for an unknown amount of time without worrying about the buffer being overwritten.
 * @note If the buffer is empty, the sample object will not be modified.
 * @param sample a pointer to a ring_buffer_sample_t object that will be filled with the current sample in the buffer.
 * @return ring_buffer_status_t
 */
ring_buffer_status_t ring_buffer_get_current_copy(const ring_buffer_t* const rb, ring_buffer_sample_t* const sample);

/**
 * @brief Reads the oldest value in the ring buffer (the one that will be overwritten next).
 * Note that the queried pointer is actual live data that might be modified by another push.
 * Consider this data short lived and copy it if you want to hold it for an unknown
 * amount of time. Alternatively, consider using the get_oldest_copy function to get a copy of the oldest sample instead of a pointer to it.
 *
 * @param sample Pointer to a pointer that will be set to the oldest sample in the buffer.
 * @note If the buffer is empty, the sample pointer will not be modified.
 * @note The oldest sample is the one that was added first and will be overwritten when the buffer is full and a new sample is pushed.
 */
ring_buffer_status_t ring_buffer_get_oldest(ring_buffer_t* const rb, ring_buffer_sample_t** const sample);

/**
 * @brief Returns a copy of the oldest value in the ring buffer (the one that will be overwritten next).
 * This function is useful when you want to read a value that might get changed sometime later in the process.
 *
 * @param sample : Pointer to a ring_buffer_sample_t object that will be filled with the oldest sample in the buffer.
 * @note If the buffer is empty, the sample object will not be modified.
 * @note The oldest sample is the one that was added first and will be overwritten when
 * @return ring_buffer_status_t
 */
ring_buffer_status_t ring_buffer_get_oldest_copy(ring_buffer_t* const rb, ring_buffer_sample_t* const sample);

/**
 * @brief Gets a range of N samples from the ring buffer, starting from either the oldest or the most recent sample.
 * This function cannot work with live samples (as aligning a pointer to a sample in the buffer is not possible without knowing structure
 * or the current layout of the ring buffer).
 * => To prevent reading or writing outside the buffer (close to its bounds), this function will only work with copies and do the maths itself.
 *
 * @param result Pointer to a ring_buffer_query_result_t structure that will be filled with the query results.
 * @param num_samples The number of samples to retrieve.
 * @param kind The kind of range query (RB_QUERY_KIND_FROM_OLDEST or RB_QUERY_KIND_FROM_RECENT).
 * @note If the buffer has fewer than num_samples, only the available samples will be returned.
 * @note The samples array must be pre-allocated with enough space to hold num_samples objects.
 * @note Ordering of the returned samples:
 *       - RB_QUERY_KIND_FROM_OLDEST: chronological order (oldest of the selection first).
 *       - RB_QUERY_KIND_FROM_RECENT: reverse chronological order (most recent sample first, counting backwards).
 */
ring_buffer_status_t ring_buffer_get_n_samples_from_ends(ring_buffer_t* const rb,
                                                         ring_buffer_query_result_t* const result,
                                                         const uint16_t num_samples,
                                                         const rb_query_kind_t kind);

/**
 * @brief Variant of the get_n_samples_from_ends function that allows to specify the direction in which to read the samples (forward or backward).
 * This allows to read N samples starting from a given sample index, counting either forward or backward in the buffer.
 * A good use case for this function is to read N samples starting from a given sample index, counting backward to get the most recent samples.
 * If you want to read samples around a given sample index, you can use this function twice with different directions
 * (RB_QUERY_RANGE_FORWARD and RB_QUERY_RANGE_BACKWARD) and then merge the results.
 *
 * @note the index here is the index stored in each ring_buffer_sample_t object, not the index of the buffer itself (which makes no sense outside of
 * this context).
 * @note this relies on the sample `index` field increasing monotonically (modulo 65536) as samples are pushed, which is what allows
 *       mapping a sample index to a buffer position in O(1) relative to the current (newest) sample.
 * @note `start_index` must be the current index or a past index at most 65535 samples behind it.
 *       Future indices and older wraps are outside the contract. If the requested past index is older
 *       than the retained window, the oldest sample is used as the starting point. Reading stops at
 *       the buffer bounds, so fewer than num_samples samples may be returned.
 *
 * @param result Pointer to a ring_buffer_query_result_t structure that will be filled with the query results.
 * @param result->query_samples must be pre-allocated with enough space for num_samples objects.
 * @param start_index : The sample index to start reading from (the index stored in the ring_buffer_sample_t object, not the buffer index).
 * @param num_samples The number of samples to retrieve.
 * @param direction The direction in which to read the samples (RB_QUERY_RANGE_FORWARD or RB_QUERY_RANGE_BACKWARD).
 * @return ring_buffer_status_t
 */
ring_buffer_status_t ring_buffer_get_samples_range_direction(ring_buffer_t* const rb,
                                                             ring_buffer_query_result_t* const result,
                                                             const uint16_t start_index,
                                                             const uint16_t num_samples,
                                                             const ring_buffer_query_range_direction_t direction);

/**
 * @brief Reads a series of samples from the ring buffer, starting from a given sample index and ending at another sample index.
 * Note that the indices here are the indices stored in each ring_buffer_sample_t object, not the indices of the buffer itself (which makes no sense
 * outside of this context). This function is useful when you want to read a range of samples around a given sample index, regardless of the current
 * layout of the ring buffer.
 *
 * @note same assumptions as get_samples_range_direction: sample indices must increase monotonically (modulo 65536),
 *       and `start_index` must be the current index or a past index at most 65535 samples behind it.
 *       Future indices and older wraps are outside the contract. If the requested start is older than
 *       the retained window, the oldest sample is used as the effective start.
 * @note the range is inclusive on both ends and wraps around the 16-bit index space
 *       (e.g. start_index=65535, end_index=2 selects indices 65535, 0, 1, 2).
 * @note samples are returned in chronological order (ascending index, from start_index towards end_index),
 *       capped to the retained samples.
 *
 * @param result  Pointer to a ring_buffer_query_result_t structure that will be filled with the query results.
 * @param start_index The sample index to start reading from (the index stored in the ring_buffer_sample_t object, not the buffer index).
 * @param end_index The sample index to stop reading at (the index stored in the ring_buffer_sample_t object, not the buffer index).
 * @param result->query_samples must be pre-allocated with enough space for the requested range (it will be capped to what is stored).
 *
 * @return ring_buffer_status_t
 */
ring_buffer_status_t ring_buffer_get_samples_from_indices_range(ring_buffer_t* const rb,
                                                                ring_buffer_query_result_t* const result,
                                                                const uint16_t start_index,
                                                                const uint16_t end_index);

#ifdef __cplusplus
}
#endif

#endif // RING_BUFFER_HEADER
