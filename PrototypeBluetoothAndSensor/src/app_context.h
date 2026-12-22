#ifndef APP_CONTEXT_HEADER
#define APP_CONTEXT_HEADER

#ifdef __cplusplus
extern "C" {
#endif

#include "config.h"
#include "data/ring_buffer.h"
#include "filters/sliding_window.h"

/**
 * @brief Shared application context, used to inject a common entry point for
 * the command handlers (they need to access the instances for temperature samples data, etc.)
 */
typedef struct
{
    config_t config;            /**< Application configuration (polling rates, etc) */
    ring_buffer_t ring_buffer;  /**< Main temperature samples ring buffer           */

    // Filters
    sliding_window_t s1;
    sliding_window_t s2;
} app_context_t;

/**
 * @brief sets the whole data structure to its default values
 */
void app_context_init(app_context_t * const context);

#ifdef __cplusplus
}
#endif

#endif // APP_CONTEXT_HEADER