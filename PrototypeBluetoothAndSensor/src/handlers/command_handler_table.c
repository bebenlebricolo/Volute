// Static command-to-handler wiring (declared in command_handlers.h).
// Defined in C, not C++: array designated initializers ([Command] = handler, robust to
// enum reordering) are a C feature the firmware C++ toolchain does not support. The
// handlers themselves (command_handlers.c) are pure C as well.
#include "command_handlers.h"

// Execution-side source of truth of the command set, indexed by the command_t enum
// value. A command without an entry here is a known-but-unimplemented command (the
// dispatcher answers NOT_IMPLEMENTED). No runtime registration: the firmware command
// set is fixed at link time, and this const table lives in flash, not in RAM.
const command_handler_fn_t command_handler_table[CMD_UNKNOWN] = {
    [CMD_SET_MODE] = cmd_set_mode,
    [CMD_GET_INFO] = cmd_get_info,
    [CMD_GET_STATUS] = cmd_get_status,
    [CMD_IS_PAGINATED_SESSION] = cmd_is_paginated_session,
    [CMD_CANCEL_PAGINATED_SESSION] = cmd_cancel_paginated_session,
    [CMD_SET_SENSOR_REFRESH_RATE] = cmd_set_sensors_refresh_rate,
    [CMD_GET_SENSOR_REFRESH_RATE] = cmd_get_sensors_refresh_rate,
    [CMD_SET_SLIDING_WINDOW_SIZE] = cmd_set_sensors_sliding_window_size,
    [CMD_GET_SLIDING_WINDOW_SIZE] = cmd_get_sensors_sliding_window_size,
    [CMD_SET_SMOOTHING] = cmd_set_smoothing,
    [CMD_GET_SMOOTHING] = cmd_get_smoothing,
    [CMD_GET_LOGGING_RATE] = cmd_get_logging_rate,
    [CMD_SET_LOGGING_RATE] = cmd_set_logging_rate,
    // Drafts exist in command_handlers.c but return CMD_ERR_NOT_IMPLEMENTED until their
    // subsystem lands (pure-C ring buffer bridge, paginated session, RTC, calibration):
    // wire them here when implemented.
    // [CMD_GET_TEMP] = cmd_get_temp,
    // [CMD_GET_TEMP_UNCALIBRATED] = cmd_get_temp_uncalibrated,
    // [CMD_SET_CURRENT_TEMPERATURE] = cmd_set_current_temperature,
    // [CMD_GET_TEMPERATURES_SINGLE_SAMPLE] = cmd_get_temperatures_single_sample,
    // [CMD_GET_TEMPERATURES_RANGE] = cmd_get_temperatures_range,
    // [CMD_SET_RTC_TIME] = cmd_set_rtc_time,
    // [CMD_CLEAR_MEMORY] = cmd_clear_memory,
};
