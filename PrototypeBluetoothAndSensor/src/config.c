// Config module: owns the single firmware configuration instance.
// Application-side code (command handlers, main loop) accesses it through config_get()
// (typed accessor), never through a shared global.

#include "config.h"

// Single firmware configuration instance, initialized with the firmware defaults
// (designated initializers: robust to field reordering).
static config_t instance = {
    .smoothing_window_size = CONFIG_DEFAULT_SMOOTHING_WINDOW_SIZE,
    .smoothing_enabled = true,
    .sensor_refresh_rate = REFRESH_RATE_4HZ,
    .auto_logging_rate = LOGGING_RATE_1HZ,
    .working_mode = MODE_AUTO_LOGGING,
};

config_t* config_get(void)
{
    return &instance;
}
