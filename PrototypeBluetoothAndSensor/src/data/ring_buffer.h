#ifndef RING_BUFFER_HEADER
#define RING_BUFFER_HEADER

#include <cstdint>
#include <string.h>

#include "temperature_sample.h"

/**
 * @brief used to drive the range querying mechanism, where we can choose to read N samples from the oldest value,
 * N samples from the most recent value (counting backwards).
 */
enum GetRangeQueryKind
{
    FROM_OLDEST, // Used to select N samples starting from the oldest sample in the ring buffer (the one that will be overwritten next).
    FROM_RECENT  // Used to select N samples starting from the most recent sample in the ring buffer (the one that was added last).
};

/**
 * @brief Variant of the GetRangeQueryKind enum that allows to specify the direction in which to read the samples (forward or backward).
 */
enum GetRangeQueryDirection
{
    FORWARD,  // Used to select N samples counting forward from the starting sample (oldest or most recent).
    BACKWARD  // Used to select N samples counting backward from the starting sample (oldest or most recent).
};

enum RingBufferStatus
{
    RING_BUFFER_OK = 0,
    RING_BUFFER_EMPTY,
    RING_BUFFER_FULL,
    RING_BUFFER_ERROR
};


/**
 * @brief Result structure for ring buffer queries, holds the status of the query and the number of samples returned.
 */
struct RingBufferQueryResult
{
    RingBufferSample* query_samples; // pointer to the array of samples returned by the query (may be nullptr if no samples were returned)
    uint32_t num_samples;            // number of samples returned in the query (may be less than requested if the buffer has fewer samples)
};

/**
 * @brief Implements a non-owning ring buffer for storing temperature samples in a circular manner.
 * This structure does not manage memory allocation for the buffer itself; it expects a pre-allocated array of RingBufferSample
 * (e.g. `RingBufferSample storage[7200]; RingBuffer rb(storage, 7200);`).
 * The buffer is designed to hold a fixed number of samples, and when full, it will overwrite the oldest samples with new ones.
 *
 * @note Concurrency contract: this structure is only safe under cooperative use — a single execution
 * context (no ISRs, no RTOS threads) may touch it. It deliberately uses no synchronization primitives.
 */
struct RingBuffer
{
    RingBufferSample* buffer = nullptr; // Pointer to the ring buffer array
    uint32_t size = 0;                  // Size of the ring buffer (number of samples)
    uint32_t current = 0;               // Index of the current sample (top of the buffer)
    uint32_t count = 0;                 // Number of samples currently in the buffer

    RingBuffer(RingBufferSample* buf, uint32_t buf_size);

    /**
     * @brief Checks if the ring buffer is full.
     * @return true if the buffer is full, false otherwise.
     */
    bool is_full() const;

    /**
     * @brief Checks if the ring buffer is empty.
     * @return true if the buffer is empty, false otherwise.
     */
    bool is_empty() const;

    /**
     * @brief Clears the ring buffer.
     * @param zero If true, zeros out the buffer memory.
     * @note this function won't deallocate the buffer memory, it will just reset the current index and count.
     * Also, note that the buffer pointer is not owned by this structure, so it won't be freed or deleted.
     */
    RingBufferStatus clear(bool zero);

    /**
     * @brief Pushes a new sample into the ring buffer (data is copied into the buffer, not "moved").
     * @param sample The sample to be added to the buffer.
     * @note If the buffer is full, this will overwrite the oldest sample.
     */
    RingBufferStatus push(const RingBufferSample& sample);

    /**
     * @brief Get the current object (the most recently added sample) in the ring buffer.
     * Note that the queried pointer is actual live data that might be modified by another push.
     * Consider this data short lived and copy it if you want to hold it for an unknown amount of time.
     * Alternatively, consider using the get_current_copy function to get a copy of the current sample instead of a pointer to it.
     *
     * @param sample Pointer to a pointer that will be set to the current sample in the buffer.
     * @note If the buffer is empty, the sample pointer will not be modified.
     */
    RingBufferStatus get_current(RingBufferSample** const sample);

    /**
     * @brief Variant of the get_current function that returns a copy of the current sample instead of a pointer to it.
     * This allows to hold the data for an unknown amount of time without worrying about the buffer being overwritten.
     * @note If the buffer is empty, the sample object will not be modified.
     * @param sample a pointer to a RingBufferSample object that will be filled with the current sample in the buffer.
     * @return RingBufferStatus
     */
    RingBufferStatus get_current_copy(RingBufferSample* sample);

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
    RingBufferStatus get_oldest(RingBufferSample** const sample);

    /**
     * @brief Returns a copy of the oldest value in the ring buffer (the one that will be overwritten next).
     * This function is useful when you want to read a value that might get changed sometime later in the process.
     *
     * @param sample : Pointer to a RingBufferSample object that will be filled with the oldest sample in the buffer.
     * @note If the buffer is empty, the sample object will not be modified.
     * @note The oldest sample is the one that was added first and will be overwritten when
     * @return RingBufferStatus
     */
    RingBufferStatus get_oldest_copy(RingBufferSample* sample);

    /**
     * @brief Gets a range of N samples from the ring buffer, starting from either the oldest or the most recent sample.
     * This function cannot work with live samples (as aligning a pointer to a sample in the buffer is not possible without knowing structure
     * or the current layout of the ring buffer).
     * => To prevent reading or writing outside the buffer (close to its bounds), this function will only work with copies and do the maths itself.
     *
     * @param result Pointer to a RingBufferQueryResult structure that will be filled with the query results.
     * @param num_samples The number of samples to retrieve.
     * @param kind The kind of range query (FROM_OLDEST or FROM_RECENT).
     * @note If the buffer has fewer than num_samples, only the available samples will be returned.
     * @note The samples array must be pre-allocated with enough space to hold num_samples objects.
     * @note Ordering of the returned samples:
     *       - FROM_OLDEST: chronological order (oldest of the selection first).
     *       - FROM_RECENT: reverse chronological order (most recent sample first, counting backwards).
     */
    RingBufferStatus get_n_samples_from_ends(RingBufferQueryResult* const result, const uint16_t num_samples, const GetRangeQueryKind kind);


    /**
     * @brief Variant of the get_n_samples_from_ends function that allows to specify the direction in which to read the samples (forward or backward).
     * This allows to read N samples starting from a given sample index, counting either forward or backward in the buffer.
     * A good use case for this function is to read N samples starting from a given sample index, counting backward to get the most recent samples.
     * If you want to read samples around a given sample index, you can use this function twice with different directions (FORWARD and BACKWARD) and then merge the results.
     *
     * @note the index here is the index stored in each RingBufferSample object, not the index of the buffer itself (which makes no sense outside of this context).
     * @note this relies on the sample `index` field increasing monotonically (modulo 65536) as samples are pushed, which is what allows
     *       mapping a sample index to a buffer position in O(1) relative to the current (newest) sample.
     * @note if `start_index` has no exact match in the buffer, the closest available sample is used as the starting point
     *       (the current sample if `start_index` is ahead of it, the oldest sample if it is older than what is stored).
     *       Reading stops at the buffer bounds, so fewer than num_samples samples may be returned.
     *
     * @param result Pointer to a RingBufferQueryResult structure that will be filled with the query results.
     * @param result->query_samples must be pre-allocated with enough space for num_samples objects.
     * @param start_index : The sample index to start reading from (the index stored in the RingBufferSample object, not the buffer index).
     * @param num_samples The number of samples to retrieve.
     * @param direction The direction in which to read the samples (FORWARD or BACKWARD).
     * @return RingBufferStatus
     */
    RingBufferStatus get_samples_range_direction(RingBufferQueryResult* const result,
                                                 const uint16_t start_index,
                                                 const uint16_t num_samples,
                                                 const GetRangeQueryDirection direction);

    /**
     * @brief Reads a series of samples from the ring buffer, starting from a given sample index and ending at another sample index.
     * Note that the indices here are the indices stored in each RingBufferSample object, not the indices of the buffer itself (which makes no sense outside of this context).
     * This function is useful when you want to read a range of samples around a given sample index, regardless of the current layout of the ring buffer.
     *
     * @note same assumptions as get_samples_range_direction: sample indices must increase monotonically (modulo 65536),
     *       and `start_index` is clamped to the closest available sample if it has no exact match.
     * @note the range is inclusive on both ends and wraps around the 16-bit index space
     *       (e.g. start_index=65535, end_index=2 selects indices 65535, 0, 1, 2).
     * @note samples are returned in chronological order (ascending index, from start_index towards end_index).
     *
     * @param result  Pointer to a RingBufferQueryResult structure that will be filled with the query results.
     * @param start_index The sample index to start reading from (the index stored in the RingBufferSample object, not the buffer index).
     * @param end_index The sample index to stop reading at (the index stored in the RingBufferSample object, not the buffer index).
     * @param result->query_samples must be pre-allocated with enough space for the requested range (it will be capped to what is stored).
     *
     * @return RingBufferStatus
     */
    RingBufferStatus get_samples_from_indices_range(RingBufferQueryResult* const result,
                                                    const uint16_t start_index,
                                                    const uint16_t end_index);

    // Maybe add other functions that'll do a binary search on the timestamps
    // Also, maybe consider adding a custom comparator function to allow for more flexible searching (e.g. search by timestamp, index, or other criteria).
    // Because the ring buffer is a circular buffer which is filled in a continuous manner, indices and timestamps are growing monotonically, so we can use a binary search to find the closest sample to a given timestamp or index.
    // Furthermore, we could expose a virtual indexing function (ranging from 0 to count-1) that allows to access the samples in a linear manner, regardless of the current layout of the ring buffer.
    // This would allow to use standard algorithms (e.g. std::sort, std::lower_bound, etc.) on the samples in the ring buffer.
};


#endif // RING_BUFFER_HEADER