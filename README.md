# OSC: Open Slot Central

Open firmware for a slot-car track controller that speaks
[OSRP, the Open Slot Racing Protocol](https://github.com/element54/osrp). It reports the sensors of
an analog track with microsecond timestamps, switches the track power and
other outputs, and cuts the power by itself when a chaos button is pressed
(OSRP links). It speaks OSRP over USB, TCP and Bluetooth LE. SlotPilot
talks to it as the controller kind `osrp_serial` or `osrp_tcp`.

Licensed under GPL-3.0-or-later (see [LICENSE](LICENSE)).

## Status

| Part | State |
| --- | --- |
| OSC core (`lib/osc-core`): OSRP 1.0 as of the specification's commit in `osrp/` (every session vector for devices passes): lines with checksums, one session at a time (`ERR held`, expiry after 60 s), resuming a session, configuration (`cfg` as SHA-256), debouncing, events with acknowledgement and resending, outputs and links, the safe state, stored configuration and name, settings, keys and proofs (`AUTH hmac`, `KEY`), the protocol of firmware update and bootloader | done, tested on the host |
| Simulator on the host (`osc_sim`, OSRP over TCP and a serial link on stdin) | done |
| ESP-IDF firmware for the ESP32-C3 and ESP32-S3 (`ports/espressif/esp32/main`): GPIO edges stamped in the interrupt, USB Serial/JTAG, Wi-Fi with a setup access point, TCP on port 7350, mDNS, storage in NVS | ESP32-S3: tested on the Waveshare ESP32-S3-ETH-8DI-8RO with SlotPilot (USB, Wi-Fi with the setup access point, mDNS, TCP, inputs and relays, a short race); ESP32-C3: builds, not yet tried on a board |
| Ethernet (Waveshare ESP32-S3-ETH-8DI-8RO and its PoE version): DHCP, link-local or a fixed address, Wi-Fi off while the cable has one ([ports/espressif/esp32](ports/espressif/esp32/README.md#ethernet)) | rules tested on the host; builds, not yet tried on a board |
| Arduino Due firmware (`ports/arduino/due/`, PlatformIO): pin edges stamped in the interrupt, the native USB port, storage in flash | builds; not yet tried on a board |
| Raspberry Pi Pico 2 and Pico 2 W firmware (`ports/raspberrypi/pico2/`, PlatformIO with the Arduino-Pico core): pin edges stamped in the interrupt, USB, storage in flash; on the Pico 2 W also Wi-Fi with a setup access point, TCP on port 7350, mDNS | builds; not yet tried on a board |
| Bluetooth LE (ESP32-C3, ESP32-S3, Pico 2 W): the OSRP service with its scan response, pairing with bonding, two links, beside Wi-Fi | ESP32-S3: tested on the Waveshare ESP32-S3-ETH-8DI-8RO (pairing, a session); ESP32-C3 and Pico 2 W: builds, not yet tried on a board |
| Settings (`radios`, Wi-Fi network and password) and a key, switching radios off during a session, more than one TCP connection and Bluetooth LE link | in the core, used by the ESP32 and the Pico 2 W; ESP32-S3: tested on the Waveshare ESP32-S3-ETH-8DI-8RO (key, Wi-Fi settings, radios off during a session over USB and TCP, the BOOT button's reset); Pico 2 W: builds, not yet tried on a board (the Due and the Pico 2 have no radio, so no settings; the Pico 2 and the Due's build `due_update` have a key for the update) |
| Firmware update | protocol in the core; ESP32-C3 and ESP32-S3: over USB, TCP and Bluetooth LE with rollback; Raspberry Pi Pico 2 and Pico 2 W: A/B partitions with "try before you buy"; Arduino Due: in its build `due_update`, through the second flash bank (the default build `due` unchanged); a new firmware is kept only after a valid `HELLO` and a session held 30 s without a watchdog strike, or a clean `BYE`, reports `trial=1` in `HELLO` and `INFO` and refuses `UPDATE BEGIN` (`ERR busy`) until then ([docs/update.md](docs/update.md)); ESP32-S3: tested on the Waveshare ESP32-S3-ETH-8DI-8RO (update with its trial, kept after 30 s, and back to the old firmware after power was cut before); the others: builds, not yet tried on a board |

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

## Documentation

- [Wi-Fi setup](docs/wifi.md): the setup access point, the Wi-Fi
  settings, mDNS, one host at a time, radios during a session.
- [Bluetooth LE](docs/bluetooth.md): pairing, forgetting bonds, the host's
  side.
- [Firmware update](docs/update.md): the key, what a host sends, and per
  port where the image goes and what happens when it does not start.
- [Tests and simulator on the host](docs/host.md): the core against the
  OSRP test vectors, and `osc_sim` for trying a host without a board.


## Layout

- `lib/osc-core/`: the OSC core in C++17 without hardware, shared by every
  port: an ESP-IDF component to the ESP32 port, a PlatformIO library to the
  others, a plain CMake library on the host. The firmware hands it the
  host's lines, the input edges and the time (`osc::Device`) and reaches
  the pins, the random source and the flash through `osc::Hardware` and
  `osc::Storage`; the port opens and closes its connections (USB, TCP,
  Bluetooth LE) on it, and the device says which one is active. What
  every port needs around it is there as well: bytes into lines
  (`osc::LineReader`), storage in pages of raw flash
  (`osc::PagedStorage`), a lock-free ring for input edges from an
  interrupt (`osc::Ring`), the settings of the radios
  (`osc::radio_settings`) and which radios to keep on during a session
  (`osc::RadioPlan`), when a new firmware is kept (`osc::KeepRule`),
  the name the device advertises, and what every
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
