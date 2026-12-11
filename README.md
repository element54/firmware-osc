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
| OSC core (`lib/osc-core`): lines, session, configuration, debouncing, events with acknowledgement and resending, outputs, safe state, links, stored configuration | done, tested on the host |
| Simulator on the host (`osc_sim`, OSRP over TCP) | done |
| ESP-IDF firmware for the ESP32-C3 and ESP32-S3 (`ports/espressif/esp32/main`): GPIO edges stamped in the interrupt, USB Serial/JTAG, Wi-Fi with a setup access point, TCP on port 7350, mDNS, storage in NVS | builds; not yet tried on a board |
| Arduino Due firmware (`ports/arduino/due/`, PlatformIO): pin edges stamped in the interrupt, the native USB port, storage in flash | builds; not yet tried on a board |
| Raspberry Pi Pico 2 and Pico 2 W firmware (`ports/raspberrypi/pico2/`, PlatformIO with the Arduino-Pico core): pin edges stamped in the interrupt, USB, storage in flash; on the Pico 2 W also Wi-Fi with a setup access point, TCP on port 7350, mDNS | builds; not yet tried on a board |
| Bluetooth LE (ESP32-C3, ESP32-S3, Pico 2 W): the OSRP service, pairing with bonding, beside Wi-Fi | builds; not yet tried on a board |
| Firmware update | later |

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

- [Wi-Fi setup](docs/wifi.md): the setup access point, mDNS, one host at a
  time.
- [Bluetooth LE](docs/bluetooth.md): pairing, forgetting bonds, the host's
  side.
- [Tests and simulator on the host](docs/host.md): the core against the
  OSRP test vectors, and `osc_sim` for trying a host without a board.


## Layout

- `lib/osc-core/`: the OSC core in C++17 without hardware, shared by every
  port: an ESP-IDF component to the ESP32 port, a PlatformIO library to the
  others, a plain CMake library on the host. The firmware hands it the
  host's lines, the input edges and the time (`osc::Device`) and reaches
  the pins and the flash through `osc::Hardware` and `osc::Storage`. What
  every port needs around it is there as well: bytes into lines
  (`osc::LineReader`), which of several links a host talks over
  (`osc::Links`), storage in pages of raw flash (`osc::PagedStorage`), a
  lock-free ring for input edges from an interrupt (`osc::Ring`), the name
  the device advertises, and what every Bluetooth LE link shares (the
  service, pieces of the MTU, when a host may pair).
- `host/`: the tests of the core on the host and the simulator `osc_sim`
  ([docs/host.md](docs/host.md)).
- `ports/<maker>/<port>/`: the firmware for a chip or board, each with a
  README of its own.
- `docs/`: what all ports share.
- `osrp/`: the [OSRP specification](https://github.com/element54/osrp) with
  its test vectors, a Git submodule (clone with `--recurse-submodules`, or
  run `git submodule update --init`).
