#ifndef SLIDING_WINDOW_HEADER
#define SLIDING_WINDOW_HEADER

#ifdef __cplusplus
extern "C" {
#endif

#include <stdbool.h>
#include <stdint.h>

#define SLIDING_WINDOW_BUFFER_SIZE (5U) // Maximum size of the sliding window (number of samples)

/**
 * @brief Sliding window structure for storing and managing a fixed number of samples.
 *
 * @note Concurrency contract: like the ring buffer, this structure is only safe under cooperative use —
 * a single execution context (no ISRs, no RTOS threads) may touch it. It deliberately uses no
 * synchronization primitives, to keep the code simple.
 */
typedef struct
{
    uint8_t size;  // Size of the sliding window (number of samples)
    uint8_t count; // Current number of samples in the window
    uint8_t index; // Index of the next sample to be added (wraps around at size)
    uint32_t sum;  // Sum of the samples in the window

    /**
     * @brief Small ring buffer to hold the samples for the sliding window.
     */
    uint16_t samples[SLIDING_WINDOW_BUFFER_SIZE];
} sliding_window_t;

/**
 * @brief Adds a new sample and gets the average of the samples in the sliding window.
 * This function only uses integer arithmetic to avoid floating point operations, which can be slow on some microcontrollers.
 *
 * @param[in,out] window : sliding window structure.
 * @param[in]     sample : The new sample to be added to the sliding window.
 * @return uint16_t The average of the samples in the sliding window.
 */
uint16_t sliding_window_smooth(sliding_window_t* const window, uint16_t sample);

/**
 * @brief Inits/clears the sliding window and resets all internal variables.
 * @param[in,out] window sliding window structure.
 */
void sliding_window_init(sliding_window_t* const window);

/**
 * @brief Sets the maximum size of the sliding window.
 * If the new size is larger than the maximum allowed size, the function will return false and not change the size.
 * If the new size is larger than the current size, it'll grow linearly until reaching the new size, and then start overwriting the oldest samples.
 * If the new size is smaller than the current size, it'll shrink all at once, discarding the oldest samples to fit the new size.
 * @note new_size == 0 is rejected (returns false): a zero-size window would break smooth().
 * @note Existing samples are preserved on resize, so the output of smooth() is disturbed as little as possible:
 *       growing keeps the whole window (sum and average are untouched until the window fills up to the new size),
 *       shrinking keeps the newest samples and only subtracts the discarded ones from the running sum (no full recompute).
 * @param[in,out] window   : sliding window structure.
 * @param[in]     new_size : The new maximum size for the sliding window.
 * @return bool True if the size was set successfully, false otherwise.
 */
bool sliding_window_set_max_size(sliding_window_t* const window, uint8_t new_size);

#ifdef __cplusplus
}
#endif

#endif // SLIDING_WINDOW_HEADER