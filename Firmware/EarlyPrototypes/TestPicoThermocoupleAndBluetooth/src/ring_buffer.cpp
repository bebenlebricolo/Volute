#include "ring_buffer.h"


RingBuffer::RingBuffer(RingBufferSample& buf, uint32_t buf_size) :
        buffer(&buf),
        size(buf_size)
    {
    }


    bool RingBuffer::is_full() const
    {
        return count == size;
    }

    bool RingBuffer::is_empty() const
    {
        return count == 0;
    }

    // Resets counters
    RingBufferStatus RingBuffer::clear(bool zero)
    {
        if(zero == true)
        {
            // Force write all zeros in RAM
            if(buffer != nullptr)
            {
                memset(buffer, 0, size * sizeof(RingBufferSample));
            }
            else
            {
                return RING_BUFFER_ERROR;
            }
        }
        current = 0;
        count = 0;

        return RING_BUFFER_OK;
    }


    RingBufferStatus RingBuffer::push(const RingBufferSample& sample)
    {
        if(buffer == nullptr)
        {
            return RING_BUFFER_ERROR;
        }

        uint32_t next_index = (current + 1) % size;

        buffer[next_index] = sample;
        current = next_index;

        if(count <= size)
        {
            count++;
        }
        return RING_BUFFER_OK;
    }


    RingBufferStatus RingBuffer::get_current(RingBufferSample** const sample)
    {
        // No items to read.
        if(count == 0)
        {
            return RING_BUFFER_EMPTY;
        }

        *sample = &buffer[current];
        return RING_BUFFER_OK;
    }

    RingBufferStatus RingBuffer::get_current_copy(RingBufferSample* sample)
    {
        // No items to read.
        if(count == 0)
        {
            return RING_BUFFER_EMPTY;
        }

        // Copy in place to avoid returning a pointer to the buffer (which may be overwritten later).
        *sample = buffer[current];
        return RING_BUFFER_OK;
    }

    RingBufferStatus RingBuffer::get_oldest(RingBufferSample** const sample)
    {
        // No items to read.
        if(count == 0)
        {
            return RING_BUFFER_EMPTY;
        }

        uint32_t oldest_index = (current + size - count + 1) % size;
        *sample = &buffer[oldest_index];

        return RING_BUFFER_OK;
    }

    RingBufferStatus RingBuffer::get_n_samples_from_ends(RingBufferQueryResult* const result, const uint16_t num_samples, const GetRangeQueryKind kind)
    {
        if(count == 0)
        {
            result->num_samples = 0;
            return RING_BUFFER_EMPTY;
        }

        // Return N samples, counting backward from the most recent sample (current) or forward from the oldest sample (oldest_index).
        if(kind == FROM_RECENT)
        {
            uint32_t start_index = current;
            uint32_t samples_to_copy = (num_samples < count) ? num_samples : count;

            for(uint32_t i = 0; i < samples_to_copy; ++i)
            {
                // Calculate the index of the sample to copy, wrapping around the buffer if necessary.
                // Counts backward from the current index to get the most recent samples.
                uint32_t index = (start_index + size - i) % size;
                result->query_samples[i] = buffer[index];
            }
            result->num_samples = samples_to_copy;
        }

        // Counts forward from the oldest sample to get the oldest samples.
        else if(kind == FROM_OLDEST)
        {
            uint32_t oldest_index = (current + size - count + 1) % size;
            uint32_t samples_to_copy = (num_samples < count) ? num_samples : count;

            for(uint32_t i = 0; i < samples_to_copy; ++i)
            {
                // Calculate the index of the sample to copy, wrapping around the buffer if necessary.
                // Counts forward from the oldest sample to get the oldest samples.
                uint32_t index = (oldest_index + i) % size;
                result->query_samples[i] = buffer[index];
            }
            result->num_samples = samples_to_copy;
        }
        else
        {
            return RING_BUFFER_ERROR; // Invalid kind
        }

        return RING_BUFFER_OK;
    }