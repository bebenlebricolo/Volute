# commands/ — Bluetooth link protocol layer

Implementation of the communication protocol between a Bluetooth client (smartphone,
desktop terminal) and the embedded device. The protocol itself — grammar, frame limits,
command set, pagination — is specified in
[../../docs/BluetoothLinkProtocol.md](../../docs/BluetoothLinkProtocol.md), which is the
reference for both this firmware and any client application.

## Pipeline

```
RX byte stream  (Bluetooth SPP | USB CDC | GATT BLE on the Pico W)
        ↓
line reader     (one per transport) — reassembles '\n'-terminated lines
        ↓
command_parser  — line → CommandMessage_t
        ↓
command_dispatcher  — static handler table, routing
        ↓
command handlers    (application layer) — pull from the application
                                          modules: config_get(), ring buffer, ...
        ↓
command_encoder — message → transport-ready line
        ↓
TX  (response goes back to the transport the request came from)
```

The protocol layer is transport-agnostic: the same parser/dispatcher/encoder chain serves
every transport (Bluetooth SPP today, USB CDC as the debug/control link, GATT on the
Pico W later). Each transport only provides its own line reader and send path.

Two layers with a strict wall between them:

* **Protocol layer** (this directory, pure C, no application header, no hardware):
  everything below — fully testable on the host.
* **Application layer**: the command handlers, in [../handlers/](../handlers/). Handlers
  are pre-wired to the application modules through typed accessors (`config_get()`,
  ring buffer API, ...) and never receive dependencies through the dispatcher.

## Files

| File | Role |
|---|---|
| `commands.h` | Protocol vocabularies: `Command_t` (command codes), `MessageType_t` (frame kinds: CMD/NEXT/OK/ERR/EVT), `CommandError_t` (common error codes + sentinel for future command-specific codes) |
| `command_messages.h` | In-memory message model: `MessageHeader_t`, `CommandMessage_t`, `ResponseMessage_t`, `ErrorMessage_t`, `EventMessage_t`. Data structures only — no function |
| `command_resolver.{h,c}` | Wire codec vocabulary: enum ↔ text token lookup tables and decode/encode helpers for commands, message types and error codes |
| `command_parser.{h,c}` | Line → `CommandMessage_t`. Splits the frame in place (every top-level `|` becomes a `\0`), validates the grammar per frame type. Only client → device frames (CMD, NEXT) parse |
| `command_encoder.{h,c}` | `ResponseMessage_t` / `ErrorMessage_t` / `EventMessage_t` → transport-ready line (trailing `\n` included). Type-driven, refuses forbidden characters and unencodable error codes |
| `command_dispatcher.{h,c}` | Routing: indexes the static `const` handler table (`CommandHandler_Table`, owned by `../handlers/`), owns the response payload scratch, formats OK/ERR frames. No application knowledge |

## Conventions

* **Wire names are the single source of truth** for what travels on the link: they live in
  the resolver tables, the doc mirrors them. Wire names favor compact forms
  (`SET_TEMP_CAL`) over their more verbose enum counterparts (`SetCurrentTemperature`).
* **Non-owning views**: string fields in the message structs point into the caller's line
  buffer (parser) or the dispatcher payload scratch (handlers), valid until the next
  parse/dispatch. The parser may split views in place.
* **Malformed frame = discard** (the stream resynchronizes on the next `\n`), **unknown
  command = `ERR|<NAME>|<SEQ>|UNKNOWN_CMD`** (the frame is valid, the command is not).
* **No dynamic allocation, no ISR/RTOS context**: the whole layer runs in the single
  cooperative execution context of the main loop.
* **Host tests**: `pio test -e native` runs `test/test_commands` (parser, resolvers,
  encoder, dispatcher, handlers) on the PC — the layers above are deliberately free of
  any Arduino/hardware dependency to keep that possible.
