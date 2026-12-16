# OSC: Open Slot Central

Open firmware for a slot-car track controller that speaks
[OSRP, the Open Slot Racing Protocol](https://github.com/element54/osrp). It reports the sensors of
an analog track with microsecond timestamps, switches the track power and
other outputs, and cuts the power by itself when a chaos button is pressed
(OSRP chaos inputs). It speaks OSRP over USB, TCP and Bluetooth LE.
SlotPilot talks to it as the connection kind `osrp_serial`, `osrp_tcp` or
`osrp_ble`.
Without a host it runs the track by itself with the configuration a host
set last: track power on, and the chaos buttons switch it off and on
([own operation](docs/own-operation.md)).

Licensed under the [MIT License](LICENSE). Firmware images also contain the
board makers' SDKs and cores, under their own licences (e.g. ESP-IDF under
Apache-2.0, the Arduino cores for the Due and the Pico under LGPL-2.1, and on
the Pico 2 W BTstack and the CYW43 driver, licensed only for Raspberry Pi's
boards and chips): [THIRD-PARTY.md](THIRD-PARTY.md) lists them per board,
with their licence texts in [licenses/](licenses/).

## Status

| Part | State |
| --- | --- |
| OSC core (`lib/osc-core`): OSRP 1.0 as of the specification's commit in `osrp/` (every session vector for devices passes): lines with checksums, one active connection (the newest valid `HELLO` takes over), configuration with chaos inputs, debouncing, events with acknowledgement and resending, outputs, long commands with `WAIT`, name, settings, the protocol of firmware update with its trial; the own operation without a host | done, tested on the host |
| Simulator on the host (`osc_sim`, OSRP over TCP and a serial link on stdin) | done |
| ESP-IDF firmware for the ESP32-C3 and ESP32-S3 (`ports/espressif/esp32/main`): GPIO edges stamped in the interrupt, USB Serial/JTAG, Wi-Fi with a setup access point, TCP on port 7350, mDNS, storage in NVS | ESP32-S3: tested on the Waveshare ESP32-S3-ETH-8DI-8RO with SlotPilot and the protocol before its simplification (USB, Wi-Fi with the setup access point, mDNS, TCP, inputs and relays, a short race); ESP32-C3: builds, not yet tried on a board |
| Ethernet (Waveshare ESP32-S3-ETH-8DI-8RO and its PoE version): DHCP, link-local or a fixed address, Wi-Fi off while the cable has one ([ports/espressif/esp32](ports/espressif/esp32/README.md#ethernet)) | rules tested on the host; builds, not yet tried on a board |
| Arduino Due firmware (`ports/arduino/due/`, PlatformIO): pin edges stamped in the interrupt, the native USB port, storage in flash | builds; not yet tried on a board |
| Raspberry Pi Pico 2 and Pico 2 W firmware (`ports/raspberrypi/pico2/`, PlatformIO with the Arduino-Pico core): pin edges stamped in the interrupt, USB, storage in flash; on the Pico 2 W also Wi-Fi with a setup access point, TCP on port 7350, mDNS | builds; not yet tried on a board |
| Bluetooth LE (ESP32-C3, ESP32-S3, Pico 2 W): the OSRP service with its scan response, pairing with bonding, two links, beside Wi-Fi | ESP32-S3: tested on the Waveshare ESP32-S3-ETH-8DI-8RO with the protocol before its simplification (pairing, a connection); ESP32-C3 and Pico 2 W: builds, not yet tried on a board |
| Settings (`radios`, Wi-Fi network and password), switching radios off while a connection is active, more than one TCP connection and Bluetooth LE link | in the core, used by the ESP32 and the Pico 2 W; ESP32-S3: tested on the Waveshare ESP32-S3-ETH-8DI-8RO with the protocol before its simplification (Wi-Fi settings, radios off during a session over USB and TCP, the BOOT button's reset); Pico 2 W: builds, not yet tried on a board (the Due and the Pico 2 have no radio, so no settings) |
| Own operation without a host ([docs/own-operation.md](docs/own-operation.md)) | in the core, used by every port; tested on the host; not yet tried on a board |
| Firmware update | protocol in the core, over USB only; ESP32-C3 and ESP32-S3: with rollback; Raspberry Pi Pico 2 and Pico 2 W: A/B partitions with "try before you buy"; Arduino Due: in its build `due_update`, through the second flash bank (the default build `due` unchanged); a new firmware is kept at the first line 60 s after the `HELLO` of a host still active (`KEPT`), reports `trial=1` in `HELLO` and refuses `UPDATE BEGIN` (`ERR busy`) until then ([docs/update.md](docs/update.md)); ESP32-S3: tested on the Waveshare ESP32-S3-ETH-8DI-8RO with the protocol before its simplification (update with its trial, and back to the old firmware after power was cut before); the others: builds, not yet tried on a board |

## Boards

How to build, flash and wire each, with the pins it offers:

| Board | Port |
| --- | --- |
| ESP32-C3 (the first board), ESP32-S3, Waveshare ESP32-S3-ETH-8DI-8RO and its PoE version | [ports/espressif/esp32](ports/espressif/esp32/README.md) |
| Arduino Due | [ports/arduino/due](ports/arduino/due/README.md) |
| Raspberry Pi Pico 2 and Pico 2 W | [ports/raspberrypi/pico2](ports/raspberrypi/pico2/README.md) |

The core has no hardware code and lives outside the ports, so other
chips and boards only need the glue: a new board goes into the port of its
chip where it can, a new port into `ports/`, in a folder of its maker.

## Releases

Each [release](https://github.com/element54/firmware-osc/releases) has the
firmware of every board, built by CI from the release's tag, named
`osc-<version>-<board>…` with the board as the controller reports it
(`board=` in `HELLO`):

| Board | First installation, by cable | Update over OSRP (the file a host sends) |
| --- | --- | --- |
| ESP32-C3, ESP32-S3, Waveshare ESP32-S3-ETH-8DI-8RO (`esp32c3`, `esp32s3`, `esp32-s3-8di-8ro`) | `…-full.bin`, the whole image at offset 0 (`esptool write-flash 0x0 …`); it clears the settings, the name and the Bluetooth bonds. Or `…-parts.zip`, which keeps them: unpacked, `esptool --chip esp32c3 write-flash @flash_args` | `…-update.bin` |
| Arduino Due (`arduino-due`) | `…-arduino-due.bin` with bossac, or `…-arduino-due-update.bin`, the build with update ([port](ports/arduino/due/README.md)) | `…-arduino-due-update.bin` |
| Raspberry Pi Pico 2 and Pico 2 W (`pico2`, `pico2w`) | `…-install.uf2` once per board, to the BOOTSEL drive; later `osc-<version>-<board>.uf2` by hand | `…-update.bin` |

`SHA256SUMS` has the checksums of every file, `THIRD-PARTY.md` and
`…-licenses.zip` the licences of the code of others in the images.

## Documentation

- [Own operation](docs/own-operation.md): the track without a host, and
  how a host takes over.
- [Wi-Fi setup](docs/wifi.md): the setup access point, the Wi-Fi
  settings, mDNS, one host at a time, radios while a host is connected.
- [Bluetooth LE](docs/bluetooth.md): pairing, forgetting bonds, the host's
  side.
- [Firmware update](docs/update.md): what a host sends, the image mark,
  and per port where the image goes and what happens when it does not
  start.
- [Tests and simulator on the host](docs/host.md): the core against the
  OSRP test vectors, and `osc_sim` for trying a host without a board.


## Layout

- `lib/osc-core/`: the OSC core in C++17 without hardware, shared by every
  port: an ESP-IDF component to the ESP32 port, a PlatformIO library to the
  others, a plain CMake library on the host. The firmware hands it the
  host's lines, the input edges and the time (`osc::Device`) and reaches
  the pins and the flash through `osc::Hardware` and `osc::Storage`; the port opens and closes its connections (USB, TCP,
  Bluetooth LE) on it, and the device says which one is active. What
  every port needs around it is there as well: bytes into lines
  (`osc::LineReader`), storage in pages of raw flash
  (`osc::PagedStorage`), a lock-free ring for input edges from an
  interrupt (`osc::Ring`), the settings of the radios
  (`osc::radio_settings`) and which radios to keep on while a connection
  is active (`osc::RadioPlan`), the name the device advertises, and what every
  Bluetooth LE link shares (the service, the scan response, pieces of the
  MTU, when a host may pair).
- `host/`: the tests of the core on the host and the simulator `osc_sim`
  ([docs/host.md](docs/host.md)).
- `ports/<maker>/<port>/`: the firmware for a chip or board, each with a
  README of its own.
- `docs/`: what all ports share.
- `osrp/`: the [OSRP specification](https://github.com/element54/osrp) with
  its test vectors, a Git submodule (clone with `--recurse-submodules`, or
  run `git submodule update --init`).
