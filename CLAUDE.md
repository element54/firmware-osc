# CLAUDE.md

This file provides guidance to Claude Code (claude.ai/code) when working with code in this repository.

## Project

OSC (Open Slot Central) is open firmware for a slot-car track controller that speaks OSRP, the Open Slot Racing Protocol. It is C++17 with ESP-IDF on the ESP32-C3 (the first board) and the ESP32-S3, and with PlatformIO and the Arduino core on the Arduino Due. Race management software such as SlotPilot (https://github.com/element54/slotpilot) talks to it over USB or TCP. `README.md` describes it for users.

- `osrp/` is a Git submodule: the OSRP specification (`README.md`, CC-BY-4.0) with language-neutral test vectors (`test-vectors/`, CC0: CRCs and parsed lines), from https://github.com/element54/osrp. The specification is the only source of truth: this firmware and every host are tested against it, not against each other. Clone with `--recurse-submodules` or run `git submodule update --init`. A protocol change is made in the specification first (commit and push in its repository), then the submodule commit is committed here with the firmware change.
- `core/osrp/` is the OSRP core without hardware (`osrp::Device`, reaching the pins and the flash through `osrp::Hardware` and `osrp::Storage`), shared by every port. It also holds what every port needs around the device, so the ports keep only SDK glue: `LineReader` (bytes into lines, overlong ones dropped), `Links` (several links such as USB and TCP: a new connection takes over, another link only with a valid HELLO, any line while none is active), `PagedStorage` over an `osrp::Flash` (the `persist` format for boards without a key-value store: header with magic, length and CRC-32, first page written last), `Ring` and `DropCounter` (from an interrupt to the loop without read-modify-write; lost edges go to `Device::edges_lost`). Logic shared by ports goes here, test-first, not into a port. It is an ESP-IDF component in `esp32/` (`EXTRA_COMPONENT_DIRS`), a PlatformIO library in `arduino-due/` (`library.json`, linked by `lib_deps = osrp=symlink://../core/osrp`), a plain CMake library elsewhere (a future Raspberry Pi Pico 2 port would be a `pico2/` beside `esp32/`, reusing it unchanged). It must stay free of any SDK.
- `core/` builds the core on the host with CMake: its tests against the test vectors (no test framework but its own `check.hpp`; fake pins and storage shared with the simulator in `fakes/osrp/fakes.hpp`) and `osc_sim`, the core on TCP with simulated pins (Unix only). `tests/session_test.cpp` plays every conversation of `test-vectors/sessions` meant for devices to the core and checks every line it sends; `-DOSRP_VECTORS_DIR=<folder>` tests against another checkout of the vectors, e.g. changes to the specification not yet in the submodule.
- `esp32/main/` is the ESP-IDF firmware: one task owns the `osrp::Device` and is fed through queues by the GPIO interrupt (edges stamped there), USB Serial/JTAG (no console; ESP-IDF logs become OSRP log lines) and TCP (`messages.hpp`); Wi-Fi joins the network stored in NVS or opens a setup access point with a page, and announces the device by mDNS (the `espressif/mdns` component, pinned in `dependencies.lock`). The pins a track may use and the BOOT button are chosen per chip in `board.cpp` (`CONFIG_IDF_TARGET_*`), or per board with the `OSC_BOARD` choice (`main/Kconfig.projbuild`, defaults files in `esp32/boards/`); any other chip fails to build. The Waveshare ESP32-S3-ETH-8DI-8RO's relays (and those of its PoE version ESP32-S3-POE-ETH-8DI-8RO, the same pins) are on a TCA9554 expander (`expander.cpp`), numbered 49–56 past the chip's GPIOs.
- `arduino-due/` is the Arduino Due firmware (PlatformIO, `platformio.ini`; C++17 instead of the core's default C++11, so `Arduino.h` comes after the standard headers and `min`/`max` are undefined). The Arduino loop owns the `osrp::Device` (`main.cpp`); every input pin has an interrupt handler of its own (`board.cpp`, one template instance per pin) that stamps the edge with `micros()` into an `osrp::Ring`, widened to 64 bits in the loop. OSRP runs on the native USB port only: the host keeps DTR low, so `SerialUSB` would send nothing, and `usb_link.cpp` writes to the CDC endpoint itself, dropping what the host does not take within 5 ms. Pins are numbered and named as the Arduino does (D2–D53, A0–A11 as 54–65; no D0/D1, DAC or CAN pins). The uid is the chip's unique identifier and `persist` lives in the last 32 pages of the second flash bank (`flash_storage.cpp`, only the page access under `osrp::PagedStorage`, through the ROM's IAP with interrupts off). The hardware watchdog is on (1 s, `watchdogSetup`).
- Firmware update over OSRP needs authentication (HMAC challenge with a key per device, first set over a cable only).

## Commands

Host tests and simulator, from the repo root:

```sh
cmake -S core -B build/osc-host
cmake --build build/osc-host
ctest --test-dir build/osc-host --output-on-failure
build/osc-host/osc_sim [port]     # OSRP on TCP, default port 7350
```

Firmware: ESP-IDF 6.1, installed under `/opt/esp-idf` on the development machine:

```sh
. /opt/esp-idf/export.sh
cd esp32
idf.py set-target esp32c3 build     # or esp32s3; a new target starts the build afresh
```

Arduino Due firmware: PlatformIO, which fetches the toolchain and the Arduino core itself:

```sh
cd arduino-due
pio run                                       # build
pio run -t upload --upload-port /dev/ttyACM0  # flash through the programming port
```

`.github/workflows/ci.yml` runs on every push and pull request: the host tests (job `host`), the ESP32 firmware built in the `espressif/idf` image (jobs `firmware-esp32c3`, `firmware-esp32s3` and one per board) and the Due firmware with PlatformIO (`firmware-arduino-due`), binaries kept as artifacts.

## Conventions

- Everything checked in is in English: code comments, docs, commit messages.
- Licence GPL-3.0-or-later (`LICENSE`); every source file starts with `SPDX-License-Identifier: GPL-3.0-or-later`.
- Versions follow SemVer 2.0.0 (`PROJECT_VER` in `esp32/CMakeLists.txt`, `OSC_VERSION` in `arduino-due/platformio.ini`, kept equal); before 1.0.0 a breaking change raises MINOR.
- Commit messages follow Conventional Commits 1.0.0 (`feat`, `fix`, `docs`, `refactor`, `perf`, `test`, `build`, `ci`, `chore`, `style`); scopes: `core` (the OSRP core in `core/osrp`), `esp32` (the ESP-IDF firmware), `arduino-due` (the Arduino Due firmware), `host` (host tests and simulator in `core/`).
- Test-driven: the core has no hardware code, so its behaviour is built test-first on the host. Only the ESP-IDF and Arduino glue is tried on a board.
