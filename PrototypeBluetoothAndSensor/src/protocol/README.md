# protocol/ — Bluetooth link protocol layer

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
command_parser  — line → command_message_t
        ↓
command_dispatcher  — static handler table, routing
        ↓
command handlers    (application layer) — pull from the application
                                          modules: application context config, ring buffer, ...
        ↓
command_encoder — message → transport-ready line
        ↓
TX  (response goes back to the transport the request came from)
```

The protocol layer is transport-agnostic: the same line reader / parser / dispatcher /
encoder chain serves every transport (Bluetooth SPP today, USB CDC as the debug/control
link, GATT on the Pico W later). The line reader itself lives in this directory and is
shared code — each transport only owns **one reader instance**, feeds it with its RX bytes,
and provides the send path for the response.

Two layers with a strict wall between them:

* **Protocol layer** (this directory, pure C, no application header, no hardware):
  the line reader and everything below — fully testable on the host.
* **Application layer**: the command handlers, in [../handlers/](../handlers/). Handlers
  are pre-wired to the application modules through typed accessors (the application
  context config, ring buffer API, ...) and never receive dependencies through the dispatcher.

## Files

| File | Role |
|---|---|
| `line_reader.{h,c}` | Byte stream → line, one instance per transport. Reassembles `'\n'`-terminated lines, strips a trailing `'\r'`, enforces the 128-byte client → device cap (overlong line = discarded, resync on the next `'\n'`), delivers NUL-terminated lines. See "Line reader contract" below |
| `commands.h` | Protocol vocabularies: `command_t` (command codes), `message_type_t` (frame kinds: CMD/NEXT/OK/ERR/EVT), `command_error_t` (common error codes + sentinel for future command-specific codes) |
| `command_messages.h` | In-memory message model: `message_header_t`, `command_message_t`, `response_message_t`, `error_message_t`, `event_message_t`. Data structures only — no function |
| `command_resolver.{h,c}` | Wire codec vocabulary: enum ↔ text token lookup tables and decode/encode helpers for commands, message types and error codes |
| `command_parser.{h,c}` | Line → `command_message_t`. Splits the frame in place (every top-level `|` becomes a `\0`), validates the grammar per frame type. Only client → device frames (CMD, NEXT) parse |
| `command_encoder.{h,c}` | `response_message_t` / `error_message_t` / `event_message_t` → transport-ready line (trailing `\n` included). Type-driven, refuses forbidden characters and unencodable error codes |
| `command_dispatcher.{h,c}` | Routing: indexes the static `const` handler table (`command_handler_table`, owned by `../handlers/`), owns the response payload scratch, formats OK/ERR frames. No application knowledge |

## Line reader contract

The line reader (`line_reader.{h,c}`) is the first stage of the protocol layer: it turns the
raw RX byte stream of one transport into clean, NUL-terminated lines. It is
transport-agnostic code (pure C, host-testable); each transport owns **one instance** (a
`uint8_t` handle from `line_reader_register_handle()`, instances living in a static pool
inside `line_reader.c` — AvrAsyncCore i2c-style) and only feeds it bytes — the response to
a request always goes back on the transport the request came from.

Rules enforced by the reader (the wire-level frame limits live in
[../../docs/BluetoothLinkProtocol.md](../../docs/BluetoothLinkProtocol.md)):

* **Delimiter:** `'\n'` (0x0A). One trailing `'\r'` (0x0D) immediately before it is swallowed
  (terminals sending CRLF are accepted); an isolated `'\r'` makes the line `INVALID`.
  Empty lines are delivered with length 0 and discarded (the parser rejects them).
* **Frame cap:** a client → device line holds at most **128 bytes** of content. The parser
  does NOT enforce this cap — the line discipline does. A line that exceeds the cap before
  its `'\n'` is discarded, and the reader keeps discarding until the next `'\n'` (resync):
  an overlong line is never truncated into a "valid" one.
* **Delivered line:** content without the trailing `'\n'`, NUL-terminated at
  `buffer[length] == '\0'` (the parser checks this). Lines containing an embedded `'\0'`,
  or any byte `>= 0x80` (reserved binary-frame magic), are discarded.
* **Buffer ownership:** the parser splits the line **in place** (every top-level `|` becomes
  a `'\0'`), so the reader's buffer is consumed by the parse: do not reuse it before dispatch
  is done, and do not log the request after parsing without copying it. The response goes
  into a separate output buffer (`out_line` of at least `COMMAND_DISPATCHER_PAYLOAD_SIZE + 64`
  bytes, see `command_dispatcher.h`).
* **Malformed frame = silent discard.** If `command_parser_parse_message()` returns false,
  nothing is sent (no reliable NAME/SEQ can be extracted) and the stream resynchronizes on
  the next `'\n'`. A *structurally valid* frame is always answered — worst case
  `ERR|<NAME>|<SEQ>|UNKNOWN_CMD` from the dispatcher.
* **Chunking:** one RX chunk (UART read, GATT notification) may contain zero, one or several
  lines, and one line may span several chunks. The reader owns ALL the reassembly memory (a
  per-instance ring buffer, same two-cursor + capacity scheme as `tools/debug_line_reader.c`),
  so the caller feeds each whole chunk exactly once — no `consumed` counter, no poll, no chunk
  bookkeeping on the caller side. **One command at a time** (HTTP-like): a call reports at
  most one completed line; bytes chained after its `'\n'` are dropped, not buffered.
* **No dynamic allocation, no ISR/RTOS context:** state lives in a static struct, called
  from the cooperative main loop only.

Typical wiring per transport (API as declared in `line_reader.h`):

```c
line_reader_handle_t reader_id;
line_reader_register_handle(&reader_id);   // one per transport

while (transport_has_bytes()) {
    uint16_t n = transport_read(chunk, sizeof(chunk));   // one chunk, fed exactly once
    line_reader_error_t st = line_reader_read_buffer(reader_id, chunk, n);
    if (st == LINE_READER_ERROR_OK) {
        char* line; uint32_t line_length;
        // get_full_line siphons the command and resets the reader (drain automatique, no separate clear)
        line_reader_get_full_line(reader_id, &line, &line_length);  // NUL-terminated at line[line_length]
        command_message_t request;
        if (command_parser_parse_message(line, line_length, &request)) {
            char out_line[COMMAND_DISPATCHER_PAYLOAD_SIZE + 64];
            uint32_t out_len = command_dispatcher_dispatch(&request, out_line, sizeof(out_line));
            if (out_len > 0) {
                transport_send(out_line, out_len);   // same transport, trailing '\n' included
            }
        }
        // else: malformed frame, silently discarded
    }
    // LINE_READER_ERROR_READ_OK_NO_EOL: keep accumulating on the next chunk.
    // LINE_READER_ERROR_TOO_LONG / INVALID: line already discarded, stream resyncs on next '\n'.
}
```

## Responsibility split

| Stage | File | Owns | Explicitly does NOT |
|---|---|---|---|
| Transport | `main.cpp`, BT driver | feeding the reader with RX bytes, sending the response line | any framing logic |
| Line reader | `line_reader.{h,c}` | bytes → lines: `'\n'` splitting, `'\r'` strip, 128-byte cap, resync | frame grammar (CMD/NEXT shapes) |
| Parser | `command_parser.{h,c}` | line → `command_message_t`, in-place split, grammar validation | the 128-byte cap, routing |
| Dispatcher | `command_dispatcher.{h,c}` | routing via the handler table, OK/ERR frame formatting | application knowledge |
| Encoder | `command_encoder.{h,c}` | message → line (trailing `'\n'` included) | — |
| Handlers | [../handlers/](../handlers/) | application logic, pre-wired accessors | wire format, transport |

## Conventions

* **Wire names are the single source of truth** for what travels on the link: they live in
  the resolver tables, the doc mirrors them. Wire names favor compact forms
  (`SET_TEMP_CAL`) over their more verbose enum counterparts (`CMD_SET_CURRENT_TEMPERATURE`).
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
