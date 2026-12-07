// Static command-to-handler wiring (declared in command_handlers.h).
// Defined in C, not C++: array designated initializers ([Command] = handler, robust to
// enum reordering) are a C feature the firmware C++ toolchain does not support. The
// handlers themselves live in command_handlers.cpp (C++, application types): their C
// linkage (command_handlers.h) is what this table references.
#include "command_handlers.h"

// Execution-side source of truth of the command set, indexed by the Command_t enum
// value. A command without an entry here is a known-but-unimplemented command (the
// dispatcher answers NOT_IMPLEMENTED). No runtime registration: the firmware command
// set is fixed at link time, and this const table lives in flash, not in RAM.
const CommandHandlerFn_t CommandHandler_Table[COMMAND_UNKNOWN] =
{
    [SetMode] = cmd_set_mode,
    [GetInfo] = cmd_get_info,
};
