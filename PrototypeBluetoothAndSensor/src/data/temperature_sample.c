#include "temperature_sample.h"

// Very straight forward!
bool temperature_sample_is_valid(const temperature_sample_t * const sample)
{
    return (sample->unfiltered & TEMP_SAMPLE_INVALID_BIT) == 0;
}
