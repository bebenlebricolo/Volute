#include "sliding_window.h"

uint16_t sliding_window_smooth(sliding_window_t* const window, uint16_t sample)
{
    // If the window is full, subtract the oldest sample from the sum
    if(window->count == window->size)
    {
        window->sum -= window->samples[window->index];
    }
    else
    {
        window->count++;
    }

    // Add the new sample to the window and update the sum
    window->samples[window->index] = sample;
    window->sum += sample;

    // Move to the next index, wrapping around if necessary
    window->index = (window->index + 1) % window->size;
    uint16_t average = window->sum / window->count; // Integer division to get the average

    return average;
}

void sliding_window_init(sliding_window_t* const window)
{
    // Initialize the sliding window to its default state
    window->size = SLIDING_WINDOW_BUFFER_SIZE;
    window->count = 0;
    window->index = 0;
    window->sum = 0;
    for(uint8_t i = 0; i < window->size; ++i)
    {
        window->samples[i] = 0;
    }
}

bool sliding_window_set_max_size(sliding_window_t* const window, uint8_t new_size)
{
    if(new_size == 0 || new_size > SLIDING_WINDOW_BUFFER_SIZE)
    {
        return false; // 0 would break smooth() (modulo by zero); above max is not allowed
    }

    if(new_size == window->index)
    {
        return true; // Nothing to do
    }

    // Read the current window contents in chronological order (oldest first).
    // In the ring layout, the oldest sample sits at (index + size - count) % size.
    uint16_t chrono[SLIDING_WINDOW_BUFFER_SIZE];
    for(uint8_t i = 0; i < window->count; ++i)
    {
        chrono[i] = window->samples[(window->index + window->size - window->count + i) % window->size];
    }

    if(new_size < window->count)
    {
        // Shrinking: discard the oldest samples, keep the newest new_size ones.
        // The sum is updated incrementally: only the discarded samples are subtracted.
        const uint8_t discarded = window->count - new_size;
        for(uint8_t i = 0; i < discarded; ++i)
        {
            window->sum -= chrono[i];
        }

        for(uint8_t i = 0; i < new_size; ++i)
        {
            chrono[i] = chrono[i + discarded];
        }
        window->count = new_size;
    }
    // Growing: keep every sample; the sum is untouched, the window just gains free slots.

    // Relayout the kept samples contiguously from slot 0 so the ring arithmetic stays
    // valid with the new size: while count < size, smooth() appends at `index`; once
    // full, slot 0 holds the oldest sample and `index` has wrapped to 0.
    for(uint8_t i = 0; i < window->count; ++i)
    {
        window->samples[i] = chrono[i];
    }

    window->size = new_size;
    window->index = (uint8_t)(window->count % window->size);

    return true;
}