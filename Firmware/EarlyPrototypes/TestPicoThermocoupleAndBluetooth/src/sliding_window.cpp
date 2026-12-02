#include "sliding_window.h"

uint16_t SlidingWindow::smooth(uint16_t sample)
{
    // If the window is full, subtract the oldest sample from the sum
    if (count == size)
    {
      sum -= oldest_sample;
    }
    else
    {
      count++;
    }

    // Add the new sample to the window and update the sum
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
    if (new_size > SLIDING_WINDOW_BUFFER_SIZE)
    {
      return false; // Cannot exceed the maximum buffer size
    }
    clear(); // Reset the sliding window when changing the size

    size = new_size;
    return true;
}