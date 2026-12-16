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
};
