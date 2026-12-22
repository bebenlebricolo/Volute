#include "ring_buffer.h"

/**
 * @brief Maps a sample index (the `index` field, monotonically increasing modulo 65536)
 * to its distance `delta` from the current (newest) sample: delta = 0 for the newest sample,
 * delta = count-1 for the oldest one.
 *
 * `wanted_index` must be the current index or a past index at most 65535 samples behind it.
 * Future indices and older wraps are outside the contract. If the requested past index is
 * older than the retained window, it is clamped to the oldest sample.
 *
 * @return delta in [0, count-1]. Only call this when count > 0.
 */
static uint32_t locate_sample_delta(const ring_buffer_t* const rb, const uint16_t wanted_index)
{
    // Fetch the newest sample's index
    const uint16_t current_index = rb->buffer[rb->current].index;

    uint32_t distance = 0;

    // A numerically larger past index belongs to the previous 16-bit cycle.
    // E.g. wanted_index = 65533, current_index = 3 -> distance = 65536 - 65533 + 3 = 6.
    if(wanted_index > current_index)
    {
        distance = (uint32_t)(UINT16_MAX + 1U - wanted_index) + current_index;
    }
    // A numerically smaller or equal index is in the same cycle: the backwards distance is direct.
    else
    {
        distance = current_index - wanted_index;
    }

    // Past indices older than the retained window clamp to the oldest sample.
    if(distance >= rb->count)
    {
        distance = rb->count - 1U;
    }

    return distance;
}

void ring_buffer_init(ring_buffer_t* const rb, ring_buffer_sample_t* const buf, const uint32_t buf_size)
{
    rb->buffer = buf;
    rb->size = buf_size;
    rb->current = 0;
    rb->count = 0;
}

bool ring_buffer_is_full(const ring_buffer_t* const rb)
{
    return (rb->size != 0U) && (rb->count == rb->size);
}

bool ring_buffer_is_empty(const ring_buffer_t* const rb)
{
    return rb->count == 0U;
}

ring_buffer_status_t ring_buffer_clear(ring_buffer_t* const rb, bool zero)
{
    if(zero == true)
    {
        // Force write all zeros in RAM
        if(rb->buffer != NULL)
        {
            memset(rb->buffer, 0, rb->size * sizeof(ring_buffer_sample_t));
        }
        else
        {
            return RING_BUFFER_ERROR;
        }
    }
    rb->current = 0;
    rb->count = 0;

    return RING_BUFFER_OK;
}

ring_buffer_status_t ring_buffer_push(ring_buffer_t* const rb, const ring_buffer_sample_t* const sample)
{
    if(rb->buffer == NULL || rb->size == 0)
    {
        return RING_BUFFER_UNINITIALISED;
    }

    uint32_t next_index = (rb->current + 1) % rb->size;

    rb->buffer[next_index] = *sample;
    rb->current = next_index;

    // Once full, count stays at size: the oldest sample is overwritten on each push.
    if(rb->count < rb->size)
    {
        rb->count++;
    }
    return RING_BUFFER_OK;
}

ring_buffer_status_t ring_buffer_get_current(const ring_buffer_t* const rb, ring_buffer_sample_t** const sample)
{
    // No items to read.
    if(rb->count == 0)
    {
        return RING_BUFFER_EMPTY;
    }

    *sample = &rb->buffer[rb->current];
    return RING_BUFFER_OK;
}

ring_buffer_status_t ring_buffer_get_current_copy(const ring_buffer_t* const rb, ring_buffer_sample_t* const sample)
{
    // No items to read.
    if(rb->count == 0)
    {
        return RING_BUFFER_EMPTY;
    }

    // Copy in place to avoid returning a pointer to the buffer (which may be overwritten later).
    *sample = rb->buffer[rb->current];
    return RING_BUFFER_OK;
}

ring_buffer_status_t ring_buffer_get_oldest(ring_buffer_t* const rb, ring_buffer_sample_t** const sample)
{
    // No items to read.
    if(rb->count == 0)
    {
        return RING_BUFFER_EMPTY;
    }

    uint32_t oldest_index = (rb->current + rb->size - rb->count + 1) % rb->size;
    *sample = &rb->buffer[oldest_index];

    return RING_BUFFER_OK;
}

ring_buffer_status_t ring_buffer_get_oldest_copy(ring_buffer_t* const rb, ring_buffer_sample_t* const sample)
{
    // No items to read.
    if(rb->count == 0)
    {
        return RING_BUFFER_EMPTY;
    }

    uint32_t oldest_index = (rb->current + rb->size - rb->count + 1) % rb->size;
    *sample = rb->buffer[oldest_index];
    return RING_BUFFER_OK;
}

ring_buffer_status_t ring_buffer_get_n_samples_from_ends(ring_buffer_t* const rb,
                                                         ring_buffer_query_result_t* const result,
                                                         const uint16_t num_samples,
                                                         const rb_query_kind_t kind)
{
    if(result == NULL || result->query_samples == NULL)
    {
        return RING_BUFFER_ERROR;
    }

    if(rb->count == 0)
    {
        result->num_samples = 0;
        return RING_BUFFER_EMPTY;
    }

    // Return N samples, counting backward from the most recent sample (current) or forward from the oldest sample (oldest_index).
    if(kind == RB_QUERY_KIND_FROM_RECENT)
    {
        uint32_t start_index = rb->current;
        uint32_t samples_to_copy = (num_samples < rb->count) ? num_samples : rb->count;

        for(uint32_t i = 0; i < samples_to_copy; ++i)
        {
            // Calculate the index of the sample to copy, wrapping around the buffer if necessary.
            // Counts backward from the current index to get the most recent samples.
            uint32_t index = (start_index + rb->size - i) % rb->size;
            result->query_samples[i] = rb->buffer[index];
        }
        result->num_samples = samples_to_copy;
    }

    // Counts forward from the oldest sample to get the oldest samples.
    else if(kind == RB_QUERY_KIND_FROM_OLDEST)
    {
        uint32_t oldest_index = (rb->current + rb->size - rb->count + 1) % rb->size;
        uint32_t samples_to_copy = (num_samples < rb->count) ? num_samples : rb->count;

        for(uint32_t i = 0; i < samples_to_copy; ++i)
        {
            // Calculate the index of the sample to copy, wrapping around the buffer if necessary.
            // Counts forward from the oldest sample to get the oldest samples.
            uint32_t index = (oldest_index + i) % rb->size;
            result->query_samples[i] = rb->buffer[index];
        }
        result->num_samples = samples_to_copy;
    }
    else
    {
        return RING_BUFFER_ERROR; // Invalid kind
    }

    return RING_BUFFER_OK;
}

ring_buffer_status_t ring_buffer_get_samples_range_direction(ring_buffer_t* const rb,
                                                             ring_buffer_query_result_t* const result,
                                                             const uint16_t start_index,
                                                             const uint16_t num_samples,
                                                             const ring_buffer_query_range_direction_t direction)
{
    if(result == NULL || result->query_samples == NULL)
    {
        return RING_BUFFER_ERROR;
    }

    if(direction != RB_QUERY_RANGE_FORWARD && direction != RB_QUERY_RANGE_BACKWARD)
    {
        return RING_BUFFER_ERROR; // Invalid direction
    }

    if(rb->count == 0)
    {
        result->num_samples = 0;
        return RING_BUFFER_EMPTY;
    }

    // Distance of the starting sample from the current (newest) one, clamped to what is stored.
    const uint32_t delta = locate_sample_delta(rb, start_index);
    const uint32_t start_pos = (rb->current + rb->size - delta) % rb->size;

    // FORWARD = towards newer samples (decreasing delta): delta+1 samples available including the start.
    // BACKWARD = towards older samples (increasing delta): count-delta samples available including the start.
    const uint32_t available = (direction == RB_QUERY_RANGE_FORWARD) ? (delta + 1) : (rb->count - delta);
    const uint32_t samples_to_copy = (num_samples < available) ? num_samples : available;

    for(uint32_t i = 0; i < samples_to_copy; ++i)
    {
        const uint32_t index = (direction == RB_QUERY_RANGE_FORWARD) ? (start_pos + i) % rb->size : (start_pos + rb->size - i) % rb->size;
        result->query_samples[i] = rb->buffer[index];
    }
    result->num_samples = samples_to_copy;

    return RING_BUFFER_OK;
}

ring_buffer_status_t ring_buffer_get_samples_from_indices_range(ring_buffer_t* const rb,
                                                                ring_buffer_query_result_t* const result,
                                                                const uint16_t start_index,
                                                                const uint16_t end_index)
{
    if(result == NULL || result->query_samples == NULL)
    {
        return RING_BUFFER_ERROR;
    }

    if(rb->count == 0)
    {
        result->num_samples = 0;
        return RING_BUFFER_EMPTY;
    }

    // Inclusive range, wrapping around the 16-bit index space (end_index may be numerically < start_index).
    const uint32_t span = (uint32_t)(uint16_t)(end_index - start_index) + 1;

    // Reading from start_index towards end_index goes forward in time (decreasing delta).
    const uint32_t delta = locate_sample_delta(rb, start_index);
    const uint32_t available = delta + 1;
    const uint32_t samples_to_copy = (span < available) ? span : available;

    const uint32_t start_pos = (rb->current + rb->size - delta) % rb->size;
    for(uint32_t i = 0; i < samples_to_copy; ++i)
    {
        result->query_samples[i] = rb->buffer[(start_pos + i) % rb->size];
    }
    result->num_samples = samples_to_copy;

    return RING_BUFFER_OK;
}
