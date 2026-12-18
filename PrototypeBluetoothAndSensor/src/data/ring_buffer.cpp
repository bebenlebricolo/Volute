#include "ring_buffer.h"


namespace
{
    /**
     * @brief Maps a sample index (the `index` field, monotonically increasing modulo 65536)
     * to its distance `delta` from the current (newest) sample: delta = 0 for the newest sample,
     * delta = count-1 for the oldest one.
     *
     * If `wanted_index` has no exact match, it is clamped to the closest available sample:
     * the current sample when `wanted_index` is ahead of it, the oldest sample when it is
     * older than everything stored.
     *
     * @return delta in [0, count-1]. Only call this when count > 0.
     */
    uint32_t locate_sample_delta(const RingBuffer& rb, const uint16_t wanted_index)
    {
        const uint16_t current_index = rb.buffer[rb.current].index;
        const uint16_t ahead = (uint16_t)(wanted_index - current_index);

        if(ahead <= 0x8000)
        {
            // wanted_index is at or "after" the newest sample (within half the 16-bit range):
            // the closest available sample is the current one.
            return 0;
        }

        const uint16_t behind = (uint16_t)(current_index - wanted_index);
        if((uint32_t)behind >= rb.count)
        {
            // older than everything we still have: clamp to the oldest sample.
            return rb.count - 1;
        }
        return behind;
    }
}


RingBuffer::RingBuffer(RingBufferSample* buf, uint32_t buf_size) :
        buffer(buf),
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
        if(buffer == nullptr || size == 0)
        {
            return RING_BUFFER_ERROR;
        }

        uint32_t next_index = (current + 1) % size;

        buffer[next_index] = sample;
        current = next_index;

        // Once full, count stays at size: the oldest sample is overwritten on each push.
        if(count < size)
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

    RingBufferStatus RingBuffer::get_oldest_copy(RingBufferSample* sample)
    {
        // No items to read.
        if(count == 0)
        {
            return RING_BUFFER_EMPTY;
        }

        uint32_t oldest_index = (current + size - count + 1) % size;
        *sample = buffer[oldest_index];
        return RING_BUFFER_OK;
    }

    RingBufferStatus RingBuffer::get_n_samples_from_ends(RingBufferQueryResult* const result, const uint16_t num_samples, const GetRangeQueryKind kind)
    {
        if(result == nullptr || result->query_samples == nullptr)
        {
            return RING_BUFFER_ERROR;
        }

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


    RingBufferStatus RingBuffer::get_samples_range_direction(RingBufferQueryResult* const result,
                                                             const uint16_t start_index,
                                                             const uint16_t num_samples,
                                                             const GetRangeQueryDirection direction)
    {
        if(result == nullptr || result->query_samples == nullptr)
        {
            return RING_BUFFER_ERROR;
        }

        if(direction != FORWARD && direction != BACKWARD)
        {
            return RING_BUFFER_ERROR; // Invalid direction
        }

        if(count == 0)
        {
            result->num_samples = 0;
            return RING_BUFFER_EMPTY;
        }

        // Distance of the starting sample from the current (newest) one, clamped to what is stored.
        const uint32_t delta = locate_sample_delta(*this, start_index);
        const uint32_t start_pos = (current + size - delta) % size;

        // FORWARD = towards newer samples (decreasing delta): delta+1 samples available including the start.
        // BACKWARD = towards older samples (increasing delta): count-delta samples available including the start.
        const uint32_t available = (direction == FORWARD) ? (delta + 1) : (count - delta);
        const uint32_t samples_to_copy = (num_samples < available) ? num_samples : available;

        for(uint32_t i = 0; i < samples_to_copy; ++i)
        {
            const uint32_t index = (direction == FORWARD)
                                         ? (start_pos + i) % size
                                         : (start_pos + size - i) % size;
            result->query_samples[i] = buffer[index];
        }
        result->num_samples = samples_to_copy;

        return RING_BUFFER_OK;
    }


    RingBufferStatus RingBuffer::get_samples_from_indices_range(RingBufferQueryResult* const result,
                                                                const uint16_t start_index,
                                                                const uint16_t end_index)
    {
        if(result == nullptr || result->query_samples == nullptr)
        {
            return RING_BUFFER_ERROR;
        }

        if(count == 0)
        {
            result->num_samples = 0;
            return RING_BUFFER_EMPTY;
        }

        // Inclusive range, wrapping around the 16-bit index space (end_index may be numerically < start_index).
        const uint32_t span = (uint32_t)(uint16_t)(end_index - start_index) + 1;

        // Reading from start_index towards end_index goes forward in time (decreasing delta).
        const uint32_t delta = locate_sample_delta(*this, start_index);
        const uint32_t available = delta + 1;
        const uint32_t samples_to_copy = (span < available) ? span : available;

        const uint32_t start_pos = (current + size - delta) % size;
        for(uint32_t i = 0; i < samples_to_copy; ++i)
        {
            result->query_samples[i] = buffer[(start_pos + i) % size];
        }
        result->num_samples = samples_to_copy;

        return RING_BUFFER_OK;
    }