# handlers/ — application-layer command handlers

One handler per protocol command, plus the static wiring that maps commands to their
handlers: `command_handler_table` (declared in `command_handlers.h`, defined in
`command_handler_table.c` — C, for the designated initializers), referenced — but never
declared or implemented — by the dispatcher (`command_dispatcher.c`, see
[../protocol/README.md](../protocol/README.md) for the protocol layer and the pipeline).

Handlers are application-layer components: each of them is pre-wired to the application
modules it needs through typed accessors — `config_get()` (config module), the ring
buffer API, later the transfer session — and never receives dependencies through the
dispatcher. They decode the argument tokens themselves, write the response payload into
the dispatcher scratch buffer, and return a `command_error_t` (`CMD_ERR_OK` = success).

Rules of the house:

* Never touch the transport or the wire format — a handler answers with values, the
  protocol layer encodes them.
* Never touch hardware directly (Arduino/hal calls): samples come from the ring buffer,
  time from an RTC module, ... That is what keeps every handler testable on the host
  (`pio test -e native`).
* Pure C, like the application modules they are pre-wired to (config module, ring
  buffer, ...). The C++ of the project is confined to the Arduino glue (`main.cpp`).
* A new command is: an enum entry (`commands.h`), a wire name (resolver table), a handler
  here, and an entry in `command_handler_table` (command_handlers.cpp).

Current handlers: `cmd_get_info` (device identity), `cmd_set_mode` (auto-logging vs
client/server working mode).
