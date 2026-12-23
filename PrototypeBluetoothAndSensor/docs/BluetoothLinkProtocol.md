# Bluetooth link protocol

This document specifies the communication protocol between a Bluetooth client device (e.g. a
smartphone) and the embedded device (Pico + sensors, with an HC-05/06 SPP module — or a Pico W
with its onboard Cypress BLE chip).

It is the reference for both sides of the link: the embedded firmware (`protocol/` layer) and
any client application (Android, iOS, desktop terminal).

# Constraints

This communication layer should be able to encode:
* Client → device commands (downstream link)
* Device → client responses (OK / ERROR)
* Simple commands (set a property — the device acknowledges and/or returns a status)
* Single commands with paginated responses (bulk data transfer)

# Hardware limitations

* The SPP link (Bluetooth Classic, HC-05/06) is limited to a few tens of kilobytes per second
  of application payload (about 20 – 50 kB/s). The UART baud rate is *not* the bottleneck:
  the radio is.
* Bluetooth GATT (BLE, Pico W / CYW43439) is limited to notification-size payloads (up to
  about 244 bytes per notification with a negotiated MTU). Longer frames must be fragmented
  across several notifications and reassembled by the client.
* The Pico W chip does NOT support Bluetooth Classic: SPP is impossible on that hardware.
  The protocol therefore has to be portable between a raw byte stream (SPP) and a
  characteristic/notify model (GATT) without changing its framing rules.
* USB CDC (the Pico USB serial port) exposes the very same protocol as a third transport:
  same framing, same command set. It is the debug/control link — handy to drive the device
  from a desktop terminal while the Bluetooth link is being exercised.
* iOS devices do not support SPP for non-Apple certified hardware — the Pico W / GATT path is what makes the project
  usable on iPhones.

# Design principles

1. **Line-oriented text frames** (NMEA-style). One frame = one `\n`-terminated line of
   7-bit ASCII, pipe-separated top-level fields. Text is self-synchronizing: a corrupted or
   truncated frame is discarded, and the stream resynchronizes on the next `\n`.
2. **Bounded frames.** Every frame fits in a single GATT notification (see frame limits
   below). A frame never depends on stream semantics such as "everything that follows".
3. **Transport-agnostic payload.** Commands and events are defined independently of the
   transport; only the reassembly logic is shared (a line may span several GATT
   notifications, exactly like a line may span several UART reads).
4. **Pull-based throttling.** Bulk data is paginated and the client pulls the next page.
   Flow control is a protocol property, not a side effect of device-side buffering.
5. **A single exclusive client per transport.** The protocol assumes one connected client
   issuing one request at a time on a given transport. The same protocol is exposed on
   several transports at once (Bluetooth SPP for the field link, USB CDC for the
   debug/control link): each transport runs its own line discipline, and a response is
   always sent back on the transport the request came from. Two requests may still not
   be processed concurrently (cooperative dispatch), and a paginated transfer session
   is unique across transports: a second session request answers `BUSY` until the first
   one terminates. A transport drop resets every session living on that transport.

# Frame grammar

```
CMD|<NAME>|<SEQ>|<ARGS>       client → device (request)
NEXT|<SEQ>                    client → device (pull the next page of an open transfer)OK|<NAME>|<SEQ>|<PAYLOAD>     device → client (success response)
ERR|<NAME>|<SEQ>|<CODE>       device → client (error response)
EVT|<NAME>|<PAYLOAD>          device → client (spontaneous event/telemetry)
```

* The first field is the frame **type**: the link interleaves responses and spontaneous
  telemetry, and the client dispatches on the type field — never on field count or payload
  shape.
* `<NAME>` is the ASCII wire name of the command (`SET_MODE`). Numeric command identifiers
  are internal to the firmware and never appear on the wire.
* `<SEQ>` is a client-chosen token echoed verbatim in `OK`/`ERR` frames. With a single
  exclusive client it is not strictly required for correlation, but it makes debugging
  trivially unambiguous. Recommended: incrementing integer.
* `<ARGS>` / `<PAYLOAD>` contain only 7-bit ASCII tokens and numbers. The characters `|`,
  `\n` and `\r` MUST NOT appear in a payload (see "No escaping" below).
* `NEXT` is a framing primitive, not a command: it pulls the next page of the currently
  open paginated session and therefore carries no command name. The device answers with
  the session's command name in `OK`/`ERR`, so clients dispatch on `<NAME>` as usual.
  A `NEXT` arriving with no open session is answered `ERR|NEXT|<SEQ>|BAD_STATE`.
* Fields are separated by a single `|` (0x7C). Payloads use `,` (0x2C) as their internal
  separator and `;` (0x3B) as their record separator.
* Payloads are flat `key=value` pairs — no nested/JSON-like structures, since a `,` inside
  braces would be ambiguous to a delimiter-based parser.
* Case-insensitivity applies to argument/payload tokens only (`AUTO`, `4HZ`, `TEMP1`, ...
  are matched case-insensitively). The frame type (`CMD`, `OK`, `ERR`, `EVT`, `NEXT`) and
  command names are strict, case-sensitive, exactly as written. Clients SHOULD send the
  canonical uppercase form for tokens; responses always use it. `<SEQ>` is echoed
  verbatim, never compared.

## Frame limits

* Client → device frames: at most 128 bytes (commands are short).
* Device → client frames: at most 240 bytes, so that one frame maps to exactly one GATT
  notification and page sizes can be calibrated once for both transports.

## No escaping — forbidden characters

The payload grammar forbids `|`, `\n` and `\r` instead of escaping them. Payloads are
numbers, enum tokens and CSV records; there is no free text. This keeps every parser
trivial (tokenize on delimiters) and keeps the protocol debuggable from any serial
terminal.

## No checksum

The transport is already reliable (L2CAP retransmits on both SPP and BLE; the Pico ↔
HC-0x UART is short and soldered). The only realistic failure is a disconnection mid-frame,
which the line discipline absorbs: the trailing half-line is discarded, and a fresh
connection starts on a clean stream.

## Reserved magic byte (future binary frames)

A first byte with the high bit set (`>= 0x80`) is reserved for future binary frames
(`[flag][len:2][payload]`, e.g. protobuf-encoded bulk data) on the same stream. ASCII text
frames always start below `0x80`, so the two framings can coexist unambiguously. This
reservation exists so that adding binary bulk later never breaks existing text clients.

## Line discipline (device side)

How the device reassembles frames from the byte stream — client implementers should know
this because it is observable on the link:

* A frame ends at the first `\n`. A `\r` immediately before it is ignored (CRLF terminals
  are accepted); a `\r` anywhere else inside the frame makes the frame malformed.
* Client → device lines longer than 128 bytes are **silently discarded**: no `ERR` is sent
  (a truncated frame cannot be trusted, so no reliable NAME/SEQ can be echoed) and the
  device resynchronizes on the next `\n`. Clients must enforce the 128-byte limit themselves
  and must treat a missing answer as "frame dropped", not as a device failure.
* Empty lines are ignored.
* A line whose first byte is `>= 0x80` is reserved (binary frames, future work) and is
  discarded by current firmware.

# Commands

Command wire names map 1:1 to the firmware `command_t` enum (`protocol/commands.h`).
Adding a command is a table entry in the firmware, not a protocol change. The firmware
lookup table (`command_handler_lookup`) is the single source of truth for wire names and
favors compact forms over their (more verbose) enum counterparts.

| Wire name | Direction | Args | OK payload |
|---|---|---|---|
| `GET_INFO` | client → device | — | `PROT=<n>,FW=<version>,HW=<name>` |
| `SET_MODE` | client → device | `auto` \| `server` | the new mode token |
| `GET_STATUS` | client → device | — | flat status, e.g. `MODE=AUTO,TEMP1_RATE=4HZ,TEMP2_RATE=4HZ,TEMP1_WINDOW=5,TEMP2_WINDOW=5,TEMP1_SMOOTH=1,TEMP2_SMOOTH=1` |
| `IS_PAGINATED_SESSION` | client → device | — | `PAGINATED` \| `NORMAL` |
| `CANCEL_PAGINATED_SESSION` | client → device | — | — |
| `GET_TEMP` | client → device | — | `TEMP1=<a>,TEMP2=<b>,TIMESTAMP=<c>` |
| `GET_TEMP_UNCAL` | client → device | — | `TUNCAL1=<a>,TUNCAL2=<b>,TIMESTAMP=<c>` |
| `SET_TEMP_CAL` † | client → device | `<temp_celsius>` | — |
| `SET_SENSOR_RATE` | client → device | rate token | — |
| `GET_SENSOR_RATE` | client → device | — | `RATE_TEMP1=<rate>,RATE_TEMP2=<rate>` |
| `SET_WINDOW_SIZE` | client → device | integer (1–5) | — |
| `GET_WINDOW_SIZE` | client → device | — | `TEMP1=<n>,TEMP2=<n>` |
| `SET_SMOOTHING` | client → device | `0` \| `1` | — |
| `GET_SMOOTHING` | client → device | — or `TEMP1` \| `TEMP2` | `TEMP1=<a>,TEMP2=<b>` (single-sensor form: `TEMPX=<a>`), with a/b = `0` \| `1` |
| `GET_LOG_RATE` | client → device | — | `RATE=<rate>` (auto-logging mode) |
| `SET_LOG_RATE` | client → device | rate token | — (auto-logging mode) |
| `GET_TEMP_SAMPLE` † | client → device | addressing args (see below) | one CSV sample row |
| `GET_TEMP_RANGE` † | client → device | addressing args (see below) | first page, paginated |
| `SET_TIME` † | client → device | unix epoch seconds | — |
| `CLEAR_MEMORY` | client → device | — | — |

Notes:
* `GET_INFO` is the versioning hook: any client SHOULD start the session with it.
* † Handler wired but its subsystem has not landed: valid requests answer
  `ERR|<NAME>|<SEQ>|NOT_IMPLEMENTED` today (malformed args are still rejected with `BAD_ARGS`).
  The args/payload columns show the target grammar (handler doxygen in `src/handlers/command_handlers.h`).
* Mode-dependent commands (`GET_LOG_RATE`, `SET_LOG_RATE` today) return
  `ERR|<NAME>|<SEQ>|BAD_STATE` when called in the wrong working mode.
* `SET_MODE` MUST terminate any active paginated transfer session.
* SET/CANCEL commands answer `OK|<NAME>|<SEQ>` with an empty payload; the payload carries a
  value only when the device echoes an applied/normalized value (e.g. `OK|SET_MODE|<SEQ>|AUTO`).
* Valid rate tokens (sensor refresh and logging rates): `60S`, `30S`, `20S`, `10S`, `5S`, `1HZ`,
  `2HZ`, `4HZ` — `STOPPED` is rejected.
* Per-sensor assignment forms (arguments containing `=`, e.g. `TEMP1=4HZ`) are recognized by the
  SET handlers but answer `NOT_IMPLEMENTED` until per-sensor configuration lands.
* `TEMP1_*`/`TEMP2_*` fields mirror the same shared configuration values until per-sensor
  configuration lands.
* Temperatures in command payloads are Celsius with two decimals (e.g. `23.50`); an invalid
  probe reads `NA`. `TIMESTAMP` is in 1/4 second units since startup.
* `SET_WINDOW_SIZE` accepts 1 to `SLIDING_WINDOW_BUFFER_SIZE` samples (5 today): both live
  windows are resized immediately and the config mirrors the applied value.
* Sensor sampling runs at the `SET_SENSOR_RATE` period (ring buffer fill rate, all modes).
  In `MODE_AUTO_LOGGING`, the `EVT|TEMP` telemetry is emitted at the `SET_LOG_RATE` period.

## Sample addressing (MODE_SERVER)

> **Target design — not implemented yet:** `GET_TEMP_SAMPLE` and `GET_TEMP_RANGE` answer
> `NOT_IMPLEMENTED` today (no handler wired). The addressing styles below are the intended grammar.

Three addressing styles for `GET_TEMP_SAMPLE` / `GET_TEMP_RANGE` (exact tokens TBD):
* by timestamp: `ts=<1/4 s unit>`,
* by absolute sample index: `idx=<n>`,
* relative: `ref=oldest|newest,n=<count>`.

## Sample row format

One ring buffer sample as a CSV record (fields separated by `,`, records by `;`):

```
<index>,<timestamp>,<p1_corrected>,<p1_unfiltered>,<p2_corrected>,<p2_unfiltered>
```

* `<index>`: sample counter (wraps at 65535),
* `<timestamp>`: device uptime in 1/4 s units,
* temperatures in °C, two decimals.

# Paginated transfer (GET_TEMP_RANGE)

> **Target design — not implemented yet:** no handler is wired for `GET_TEMP_RANGE` (it answers
> `NOT_IMPLEMENTED`), so no paginated session can be opened today. The flow below is the intended
> protocol, kept as the design reference.

Bulk retrieval is a pull-based, snapshotted, paginated session:

1. `CMD|GET_TEMP_RANGE|42|<addressing args>` — the device freezes the target sample range
   (`from`, `to`) and answers with the first page:
   `OK|GET_TEMP_RANGE|42|MORE,<page_from>,<page_to>,<remaining>;<row>;<row>;...`
2. The client pulls the next page with `NEXT|43|`. The device answers with the session's
   command name and the `NEXT` frame's sequence token:
   `OK|GET_TEMP_RANGE|43|MORE,<page_from>,<page_to>,<remaining>;<row>;...`
3. Each page carries its own sample index bounds (`page_from`, `page_to`), so the client can
   detect gaps or duplicates on its own (e.g. a lost `NEXT` and a client retry).
4. The last page carries `LAST` instead of `MORE` and terminates the session.
5. The page size (number of rows) is computed by the firmware from the frame limit — it is
   never negotiated.
6. **Overlap guard:** the ring buffer keeps being written while the session is open. Before
   serving a page, the device checks that the page start has not been overwritten by the
   circular write. If it has, it answers `ERR|GET_TEMP_RANGE|<SEQ>|RANGE_LOST` and the session
   dies. With a 30-minute buffer and multi-second transfers this is mostly theoretical
   (e.g. a client stalling for half an hour), but the device must never serve silently
   corrupted data.

Session lifecycle: the session lives in the connection. It dies on `LAST`, on `RANGE_LOST`,
on `SET_MODE`, on `CLEAR_MEMORY`, and on disconnection. There is no timeout-based revival: a client that
reconnects starts a new query. While a session is open, `IS_PAGINATED_SESSION` reports its state
(`PAGINATED`/`NORMAL`) and `CANCEL_PAGINATED_SESSION` terminates it: both remain usable during a session.

# Events

Spontaneous telemetry sent by the device in MODE_AUTO_LOGGING mode (and any other mode for status
events). Same line discipline, first field `EVT`:

```
EVT|TEMP|<t>,<p1>,<p2>            periodic temperatures (MODE_AUTO_LOGGING)
EVT|BUTTON|<t>,<pressed|released>
EVT|PROBE|<probe>,<connected|lost>
```

(Only `EVT|TEMP` is emitted today: in `MODE_AUTO_LOGGING`, at the period configured by
`SET_LOG_RATE`, with payload `<t>,<p1>,<p2>` — `t` in 1/4 s units since startup, temperatures
in °C with two decimals (`NA` when a probe is invalid). `EVT|BUTTON` and `EVT|PROBE` are not
emitted yet.)

# Error codes

Canonical `ERR` codes (common set — shared by every command):

| Code | Meaning |
|---|---|
| `BAD_ARGS` | malformed or out-of-range arguments |
| `BAD_STATE` | command not available in the current working mode |
| `UNINITIALIZED` | command handlers invoked before an application context was wired via `command_handlers_init()` |
| `RANGE_LOST` | paginated session data overwritten by the ring buffer |
| `SESSION_ALREADY_OPENED` | a paginated exchange is already ongoing: cancel it or drain it with `NEXT` |
| `NOT_FOUND` | requested sample/timestamp outside of what the memory holds |
| `UNKNOWN_CMD` | wire name not in the command table |
| `BUSY` | a previous bulk transfer is still being drained (transient, retry) |
| `NOT_IMPLEMENTED` | command is known but has no handler yet (firmware work in progress) |

`RANGE_LOST`, `SESSION_ALREADY_OPENED` and `BUSY` are defined in the firmware resolver but no
wired handler returns them yet (firmware WIP). `UNINITIALIZED` (context not wired) and
`NOT_FOUND` (empty ring buffer) are returned by the temperature handlers.

Command-specific codes may be appended after this common set (the firmware marks the
boundary with a sentinel in `command_error_t`); they are never inserted in between, so the
common codes are stable. Clients MUST treat an unknown code as a generic failure: codes
are text tokens, an unknown one never breaks the frame parse.

# Layering (implementation guide)

```
Transport   SPP byte stream         | USB CDC byte stream | GATT NUS-style (RX char + TX char notify)
Framing     line text (\n)          | line text (\n)      | line text (\n, one frame ≤ 240 B per notification)
Codec       CSV text                | CSV text today, protobuf possible later (magic byte)
Handlers    cmd_set_mode, cmd_get_range, ...  (application layer: pre-wired to the
            application modules — config, ring_buffer, ... — never to the transport)
App         config, ring_buffer, transfer session (never aware of the protocol)
```

* The firmware dispatcher (`command_dispatcher_dispatch(request, out_line, capacity)`) is
  pure: parsed request in, encoded response line out, no transport dependency — testable
  on host without any Bluetooth hardware.
* Command handlers are application-layer components: each of them is pre-wired to the
  application modules it needs through typed accessors (e.g. `application_context.config`, the ring
  buffer API) instead of receiving dependencies through the dispatcher. They decode the
  argument tokens, return the response payload plus a status, and know neither the wire
  format nor the transport.
* The GATT mapping (Pico W) is a Nordic-UART-style service: one write characteristic for
  `CMD` frames, one notify characteristic for `OK`/`ERR`/`EVT` frames. A frame that does
  not fit a notification is fragmented; the client reassembles until `\n`.

# Future work

* **Binary bulk frames** (magic byte ≥ `0x80`, length-prefixed) with protobuf payloads
  (nanopb on the firmware side, native protobuf in the apps). Motivation: schema
  versioning and multi-language tooling — not transport compatibility, which the text
  protocol already provides. Decode tooling (`protoc --decode_raw`) replaces the terminal
  for captured streams.
* **Pico W / GATT transport** with the same protocol, for iPhone support.
* Calibration of the page size against the 240-byte frame limit on real hardware.
* Exact addressing tokens for sample queries (timestamp / index / relative).
