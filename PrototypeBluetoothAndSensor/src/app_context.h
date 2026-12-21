#ifndef APP_CONTEXT_HEADER
#define APP_CONTEXT_HEADER

#ifdef __cplusplus
extern "C" {
#endif

#include "config.h"
#include "data/ring_buffer.h"

/**
 * @brief Shared application context, used to inject a common entry point for
 * the command handlers (they need to access the instances for temperature samples data, etc.)
 */
typedef struct
{
    config_t config;            /**< Application configuration (polling rates, etc) */
    ring_buffer_t ring_buffer;  /**< Main temperature samples ring buffer           */
} app_context_t;


#ifdef __cplusplus
}
#endif

#endif // APP_CONTEXT_HEADER