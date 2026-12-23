# handlers/ — application-layer command handlers

One handler per protocol command, plus the static wiring that maps commands to their
handlers: `command_handler_table` (declared in `command_handlers.h`, defined in
`command_handler_table.c` — C, for the designated initializers), referenced — but never
declared or implemented — by the dispatcher (`command_dispatcher.c`, see
[../protocol/README.md](../protocol/README.md) for the protocol layer and the pipeline).

Handlers are application-layer components: each of them is pre-wired to the application
modules it needs through typed accessors — `application_context.config`, the ring
buffer API, the session API — and never receives dependencies through the
dispatcher. They decode the argument tokens themselves, write the response payload into
the dispatcher scratch buffer, and return a `command_error_t` (`CMD_ERR_OK` = success).

Rules of the house:

* Never touch the transport or the wire format — a handler answers with values, the
  protocol layer encodes them.
* Never touch hardware directly (Arduino/hal calls): samples come from the ring buffer,
  time from an RTC module, ... That is what keeps every handler testable on the host
  (`pio test -e native`).
* Pure C, like the application modules they are pre-wired to (config, ring buffer,
  session). The C++ of the project is confined to the Arduino glue (`main.cpp`).
* A new command is: an enum entry (`commands.h`), a wire name (resolver table), a handler
  here, and an entry in `command_handler_table` (`command_handler_table.c`).

All 20 commands of the `command_t` enum have an entry in `command_handler_table`.
Fully wired handlers: `cmd_get_info`, `cmd_set_mode`, `cmd_get_status`, `cmd_is_paginated_session`,
`cmd_cancel_paginated_session`, `cmd_get_temp`, `cmd_get_temp_uncalibrated`, `cmd_clear_memory`,
the refresh-rate / sliding-window / smoothing / logging-rate get+set pairs. The remaining
commands have draft handlers returning `CMD_ERR_NOT_IMPLEMENTED` (calibration, sample
addressing, paginated range, RTC subsystems not wired yet).
