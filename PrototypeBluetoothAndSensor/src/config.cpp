// Config module: owns the single firmware configuration instance.
// Application-side code (command handlers, main loop) accesses it through config_get()
// (typed accessor), never through a shared global.

#include "config.h"

// Single firmware configuration instance, default-initialized per the member
// initializers of struct Config.
static Config instance;

Config* config_get(void)
{
    return &instance;
}
