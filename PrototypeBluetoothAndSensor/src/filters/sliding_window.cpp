#include "sliding_window.h"

uint16_t SlidingWindow::smooth(uint16_t sample)
{
    // If the window is full, subtract the oldest sample from the sum
    if (count == size)
    {
      sum -= samples[index];
    }
    else
    {
      count++;
    }

    // Add the new sample to the window and update the sum
    samples[index] = sample;
    sum += sample;

    // Move to the next index, wrapping around if necessary
    index = (index + 1) % size;
    uint16_t average = sum / count; // Integer division to get the average

    return average;
}

void SlidingWindow::clear()
{
    // Initialize the sliding window to its default state
    size = SLIDING_WINDOW_BUFFER_SIZE;
    count = 0;
    index = 0;
    sum = 0;
    for (uint8_t i = 0; i < size; ++i)
    {
        samples[i] = 0;
    }
}

SlidingWindow::SlidingWindow() : size(SLIDING_WINDOW_BUFFER_SIZE), count(0), index(0), sum(0)
{
    clear();
}

bool SlidingWindow::set_max_size(uint8_t new_size)
{
    if (new_size == 0 || new_size > SLIDING_WINDOW_BUFFER_SIZE)
    {
      return false; // 0 would break smooth() (modulo by zero); above max is not allowed
    }

    if (new_size == size)
    {
      return true; // Nothing to do
    }

    // Read the current window contents in chronological order (oldest first).
    // In the ring layout, the oldest sample sits at (index + size - count) % size.
    uint16_t chrono[SLIDING_WINDOW_BUFFER_SIZE];
    for (uint8_t i = 0; i < count; ++i)
    {
      chrono[i] = samples[(index + size - count + i) % size];
    }

    if (new_size < count)
    {
      // Shrinking: discard the oldest samples, keep the newest new_size ones.
      // The sum is updated incrementally: only the discarded samples are subtracted.
      const uint8_t discarded = count - new_size;
      for (uint8_t i = 0; i < discarded; ++i)
      {
        sum -= chrono[i];
      }
      for (uint8_t i = 0; i < new_size; ++i)
      {
        chrono[i] = chrono[i + discarded];
      }
      count = new_size;
    }
    // Growing: keep every sample; the sum is untouched, the window just gains free slots.

    // Relayout the kept samples contiguously from slot 0 so the ring arithmetic stays
    // valid with the new size: while count < size, smooth() appends at `index`; once
    // full, slot 0 holds the oldest sample and `index` has wrapped to 0.
    for (uint8_t i = 0; i < count; ++i)
    {
      samples[i] = chrono[i];
    }

    size = new_size;
    index = (uint8_t)(count % size);

    return true;
}