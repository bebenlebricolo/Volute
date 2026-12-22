#include "app_context.h"
#include "config.h"

void app_context_init(app_context_t * const context)
{
    config_init(&context->config);
    memset(context->ring_buffer.buffer, 0U, context->ring_buffer.size);
    sliding_window_init(&context->s1);
    sliding_window_init(&context->s2);
}