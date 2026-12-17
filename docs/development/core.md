# The OSC core

The device side of OSRP without hardware, shared by every port: `lib/osc-core/` (headers in `include/osc/`, sources in `src/`), built and tested on the host in `host/` ([testing.md](testing.md)).

Elsewhere:

- how the ports use it: [port-esp32.md](port-esp32.md), [port-pico2.md](port-pico2.md), [port-arduino-due.md](port-arduino-due.md);
- the connections and radios: [connections.md](connections.md);
- the own operation: [own-operation.md](own-operation.md);
- the firmware update: [update.md](update.md).

Sections:

- [The OSRP specification](#the-osrp-specification)
- [The core library](#the-core-library)
- [`osc::Device`](#oscdevice): its files, what the port calls, which connection is active
- [Lines, commands and ticks](#lines-commands-and-ticks)
- [Inputs, events and logs](#inputs-events-and-logs)
- [Features and settings](#features-and-settings)
- [Storage](#storage)
- [Helpers for the ports](#helpers-for-the-ports)
- [Where the core is built](#where-the-core-is-built)

## The OSRP specification

`osrp/` is a Git submodule from https://github.com/element54/osrp, both parts MIT:

- the OSRP specification (`README.md`);
- language-neutral test vectors (`test-vectors/`: CRCs and parsed lines).

The specification is the only source of truth: this firmware and every host are tested against it, not against each other. Clone with `--recurse-submodules` or run `git submodule update --init`.

A protocol change is made in the specification first (commit and push in its repository), then the submodule commit is committed here with the firmware change.

## The core library

`lib/osc-core/` is the OSC core, the device side of OSRP, without hardware, shared by every port. Headers are `osc/…`, the namespace is `osc`, all named after the firmware, apart from the `osrp/` submodule with the protocol.

## `osc::Device`

`osc::Device` reaches the pins through `osc::Hardware` and the flash through `osc::Storage` (keys in [Storage](#storage)).

### Files

| File | What it holds |
| --- | --- |
| `device.hpp` | The class. |
| `device.cpp` | Connections, HELLO, commands, events, ticks, long commands. |
| `device_io.cpp` | Configuration, inputs, outputs, chaos inputs, the own operation. |
| `device_settings.cpp` | Name and settings. |
| `device_update.cpp` | Update. |
| `device_parts.hpp` | Internal helpers for responses and fields. |

### What the port calls

- **Start:** `begin(now, Start)`, with `Start::PowerUp` only for a power-on reset, else `Start::Other`.
- **Connections:** it opens and closes its connections on the device: `opened(ConnId, Transport, now)`, `closed`, `receive`. Transports are `Transport::Serial`, `Tcp`, `Ble`; a UART bridged by a radio module counts as `Tcp`.
- **Output:** taken per connection with `take_output(ConnId)`.
- **Ended connections:** `take_ended` gives the TCP or Bluetooth LE connections the device ended because a valid `HELLO` on another connection took over; the port closes them. A serial link stays open, no longer active.
- **Requests:** the port carries out `take_request()` (`Restart`, `Apply`) after sending.

### The active connection

There are no sessions:

- the newest valid `HELLO` makes its connection active (`active()`, `active_transport()`);
- on a connection that is not active only `HELLO` is answered;
- the end of the active connection and a takeover switch nothing.

## Lines, commands and ticks

- **Checksums:** every line carries its checksum (`line.cpp`: kinds C, R, E, A, T; the vectors' error order).
- **One command at a time:** a command whose first line would come after 1 s sends `WAIT` (`kWaitAfter` 500 ms, for the image hashed in steps of `kHashStep` from `poll()`).
- **Lines during a command:**
  - A lines are taken;
  - a refused `HELLO` is answered at once;
  - a valid `HELLO` is answered after the command, whose response it suppresses (an update before `APPLY` is called off);
  - other C lines are dropped.
- **Flash work in tests:** `simulate_flash_work` lets the host tests pause the device for `NAME`, `SET`, `UPDATE BEGIN` and `DATA` as the vectors' `@flash` asks.
- **Ticks:** `T <time> <last>` at least every 250 ms on the active connection (`kTickEvery` 200 ms).

## Inputs, events and logs

- `edge()` only records an edge.
- `poll()` debounces, reports, sends ticks and finishes long commands.
- `edges_lost(count, now)` logs and reads every input again, as the device does after its own flash work when `Features::flash_misses_edges`.
- Events (`IN`, `LOST`, `KEPT`) are buffered (`Features::buffer`, at least `kMinBuffer` 64), sent after `START` (`OK first=`) and acknowledged by A lines.
- `log(level, text)` sends plain text (not OSRP) on the active connection.

## Features and settings

`osc::Features` has:

| Field | What it is |
| --- | --- |
| `name` | The device's name. |
| `buffer` | The event buffer ([above](#inputs-events-and-logs)). |
| `settings` | Each an `osc::Setting` (`settings.hpp`), with a `SettingsPort`: `refuse` a combination (its reason as `ERR bad_args "…"`); `changed` for a setting in force at once. |
| `updater` | `update.hpp`; capability `update`, serial links only, `busy` in host operation and on trial ([update.md](update.md)). |
| `flash_misses_edges` | The device reads its inputs again after its own flash work ([above](#inputs-events-and-logs)). |

Changing and reading settings:

- `SET` changes one setting; restart settings answer `OK restart=1`.
- `Device::change` is a change of settings at the device itself (a button, the setup page); the port's `refuse` is asked as at `SET`.
- `Device::reset_settings` puts every setting back to its default.
- `Device::setting(key)` is a value in force.

## Storage

`osc::Device` keeps the keys `name`, `settings` and `own` in `osc::Storage`. At `begin` it erases earlier firmware's `cfg` and `key`.

Every port's storage has `name` and `own` (the own operation's configuration).

## Helpers for the ports

The core also holds what every port needs around the device, so the ports keep only SDK glue.

| Helper | What it does |
| --- | --- |
| `LineReader` | Bytes into lines, overlong ones dropped; `next_line` reads them from an Arduino stream. |
| `SerialLink` (`serial_link.hpp`) | A USB link followed once a round: `follow(open)` gives `LinkChange::Opened` or `Closed`. Its `LineReader` is cleared when it opens again, so a line cut off by a pulled cable does not spoil the next `HELLO`. Used by the Due's and the Pico's loop, and the ESP32's USB task beside the core task's own `usb_open`. |
| `SectorEraser` (`sector_eraser.hpp`) | An updater's lazy erase: each flash sector of the image erased when the first write reaches it, a bitmap since `begin`. Used by the ESP32 and Pico updaters. |
| `PagedStorage` over an `osc::Flash` | For boards without a key-value store: header with magic, length and CRC-32, first page written last; an unknown key loads nothing. |
| `Ring` and `DropCounter` | From an interrupt to the loop without read-modify-write; lost edges go to `Device::edges_lost`. |
| `WideClock` (`wide_clock.hpp`) | A 32-bit microsecond counter widened to 64 bits, never going back, and an interrupt's stamp dated on it (one a little after the reading as now). |
| `Outbox` | Bytes for a link that sends in pieces ([below](#outbox)). |
| `Button` | A board button's gestures ([below](#button)). |
| `name.hpp` | The advertised name and host names ([below](#names)). |
| `setup_page.hpp` | `osc::setup`: the Wi-Fi setup page's HTML, `refuse_network` for its form, `form_value`, the mDNS TXT records, `kJoinTimeoutMs` 20 s (how long the Pico 2 W's join may block). |
| `ble.hpp` | What every Bluetooth LE link shares ([below](#bluetooth-le)). |

### `Outbox`

Bytes for a link that sends in pieces:

- a piece stays until dropped;
- `add_lines` adds as many whole lines from the front of a text as fit, and none after the first left out (`whole_lines`);
- `next_piece` cuts a text into pieces of whole lines for a link that hands it on in pieces it may drop; a plain-text line longer than a piece is cut short.

So after `START` the response and the first events go out however many wait, and the host, seeing the gap at the next tick, sends `START` again for the rest.

### `Button`

A board button's gestures:

- a press, counted once it is no bounce (50 ms) and not at the release, as section 4.6 asks;
- held 5 s on top of it;
- a button down at start counts for nothing.

### Names

`name.hpp`:

- the name advertised over Bluetooth LE and mDNS alike: `OSRP <name>`, else `OSRP <uid>`;
- `cut_utf8` cuts at a UTF-8 character;
- `instance_name` is cut to the 63 bytes of a DNS label;
- `host_name` is `osrp-<uid>`, `access_point_name` is `OSC-<last four>`.

### Bluetooth LE

`ble.hpp`:

- the OSRP service's UUIDs;
- `piece_size` = MTU − 3;
- `scan_response` with the service data section 3.2 asks for;
- `Pairing`: a host may pair while none is bonded or for 120 s after `open`; `subscribe_within`: 5 s, 30 s in the window ([connections.md](connections.md#bluetooth-le-pairing)).

## Where the core is built

Logic shared by ports goes here, test-first, not into a port. The core must stay free of any SDK. It is linked as:

| Where | How |
| --- | --- |
| `ports/espressif/esp32/` | An ESP-IDF component (`EXTRA_COMPONENT_DIRS`). |
| `ports/arduino/due/` | A PlatformIO library (`library.json`, linked by `lib_deps = osc-core=symlink://../../../lib/osc-core`). |
| `ports/raspberrypi/pico2/` | The same way. |
| Elsewhere | A plain CMake library. |
