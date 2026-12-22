#include "app_context.h"
#include "config.h"

void app_context_init(app_context_t * const context)
{
    config_init(&context->config);
    ring_buffer_init(&context->ring_buffer, NULL, 0U);
    sliding_window_init(&context->s1);
    sliding_window_init(&context->s2);
}