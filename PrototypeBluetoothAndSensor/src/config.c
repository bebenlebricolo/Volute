// Config module: owns the single firmware configuration instance.
// Application-side code (command handlers, main loop) accesses it through config_get()
// (typed accessor), never through a shared global.

#include "config.h"

// Single firmware configuration instance, initialized with the firmware defaults
// (designated initializers: robust to field reordering).
static Config instance =
{
    .smoothing_window_size = CONFIG_DEFAULT_SMOOTHING_WINDOW_SIZE,
    .smoothing_enabled = true,
    .sensor_refresh_rate = RefreshRate_4Hz,
    .auto_logging_rate = LoggingRate_1Hz,
    .working_mode = AutoLogging,
};

Config* config_get(void)
{
    return &instance;
}
