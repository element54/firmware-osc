# CLAUDE.md

This file provides guidance to Claude Code (claude.ai/code) when working with code in this repository.

## Project

OSC (Open Slot Central) is open firmware for a slot-car track controller that speaks OSRP, the Open Slot Racing Protocol. It is C++17 with ESP-IDF on the ESP32-C3 (the first board) and the ESP32-S3, with PlatformIO and the Arduino core on the Arduino Due, and with PlatformIO and the Arduino-Pico core on the Raspberry Pi Pico 2 and Pico 2 W. Race management software such as SlotPilot (https://github.com/element54/slotpilot) talks to it over USB or TCP. `README.md` describes it for users.

- `osrp/` is a Git submodule: the OSRP specification (`README.md`, CC-BY-4.0) with language-neutral test vectors (`test-vectors/`, CC0: CRCs and parsed lines), from https://github.com/element54/osrp. The specification is the only source of truth: this firmware and every host are tested against it, not against each other. Clone with `--recurse-submodules` or run `git submodule update --init`. A protocol change is made in the specification first (commit and push in its repository), then the submodule commit is committed here with the firmware change.
- `core/osrp/` is the OSRP core without hardware (`osrp::Device`, reaching the pins and the flash through `osrp::Hardware` and `osrp::Storage`), shared by every port. It also holds what every port needs around the device, so the ports keep only SDK glue: `LineReader` (bytes into lines, overlong ones dropped), `Links` (several links such as USB and TCP: a new connection takes over, another link only with a valid HELLO, any line while none is active), `PagedStorage` over an `osrp::Flash` (the `persist` format for boards without a key-value store: header with magic, length and CRC-32, first page written last), `Ring` and `DropCounter` (from an interrupt to the loop without read-modify-write; lost edges go to `Device::edges_lost`). Logic shared by ports goes here, test-first, not into a port. It is an ESP-IDF component in `esp32/` (`EXTRA_COMPONENT_DIRS`), a PlatformIO library in `arduino-due/` (`library.json`, linked by `lib_deps = osrp=symlink://../core/osrp`), and in `pico2/` (the same way), a plain CMake library elsewhere. It must stay free of any SDK.
- `core/` builds the core on the host with CMake: its tests against the test vectors (no test framework but its own `check.hpp`; fake pins and storage shared with the simulator in `fakes/osrp/fakes.hpp`) and `osc_sim`, the core on TCP with simulated pins (Unix only). `tests/session_test.cpp` plays every conversation of `test-vectors/sessions` meant for devices to the core and checks every line it sends; `-DOSRP_VECTORS_DIR=<folder>` tests against another checkout of the vectors, e.g. changes to the specification not yet in the submodule.
- `esp32/main/` is the ESP-IDF firmware: one task owns the `osrp::Device` and is fed through queues by the GPIO interrupt (edges stamped there), USB Serial/JTAG (no console; ESP-IDF logs become OSRP log lines) and TCP (`messages.hpp`); Wi-Fi joins the network stored in NVS or opens a setup access point with a page, and announces the device by mDNS (the `espressif/mdns` component, pinned in `dependencies.lock`). The pins a track may use and the BOOT button are chosen per chip in `board.cpp` (`CONFIG_IDF_TARGET_*`), or per board with the `OSC_BOARD` choice (`main/Kconfig.projbuild`, defaults files in `esp32/boards/`); any other chip fails to build. The Waveshare ESP32-S3-ETH-8DI-8RO's relays (and those of its PoE version ESP32-S3-POE-ETH-8DI-8RO, the same pins) are on a TCA9554 expander (`expander.cpp`), numbered 49–56 past the chip's GPIOs.
- `arduino-due/` is the Arduino Due firmware (PlatformIO, `platformio.ini`; C++17 instead of the core's default C++11, so `Arduino.h` comes after the standard headers and `min`/`max` are undefined). The Arduino loop owns the `osrp::Device` (`main.cpp`); every input pin has an interrupt handler of its own (`board.cpp`, one template instance per pin) that stamps the edge with `micros()` into an `osrp::Ring`, widened to 64 bits in the loop. OSRP runs on the native USB port only: the host keeps DTR low, so `SerialUSB` would send nothing, and `usb_link.cpp` writes to the CDC endpoint itself, dropping what the host does not take within 5 ms. Pins are numbered and named as the Arduino does (D2–D53, A0–A11 as 54–65; no D0/D1, DAC or CAN pins). The uid is the chip's unique identifier and `persist` lives in the last 32 pages of the second flash bank (`flash_storage.cpp`, only the page access under `osrp::PagedStorage`, through the ROM's IAP with interrupts off). The hardware watchdog is on (1 s, `watchdogSetup`).
- `pico2/` is the Raspberry Pi Pico 2 (RP2350) firmware (PlatformIO, `platformio.ini` with two environments: `pico2`, USB only, which leaves out `src/wifi/` by `build_src_filter`; `pico2w`, which adds Wi-Fi with `-DOSC_WIFI=1`). The platform is Max Gerhardt's `platform-raspberrypi`, pinned to a commit, with the Arduino-Pico core (`board_build.core = earlephilhower`, the default of the boards `rpipico2` and `rpipico2w`); `platform_packages` pins the Arduino-Pico 6.0.0 release archive, since the platform's manifest names a Git checkout that clones the whole Pico SDK. Pins are the GPIO numbers named as printed (GP1–GP22, GP26–GP28; no GP0, and GP23–25 and GP29 belong to the board), pull-ups only (pull-downs latch on the RP2350, erratum E9). Edges are stamped with `time_us_64()` in the interrupt (`attachInterruptParam`, one handler for all pins) into an `osrp::Ring`; pins are driven through the Pico SDK directly, since `pinMode` drives a pin low before `digitalWrite` could set it. USB is the core's `Serial` with `ignoreFlowControl` (DTR low), never writing more than `availableForWrite` and dropping what the host does not take within 5 ms; the link counts as closed while TinyUSB is not `tud_ready()`. The uid is the chip's unique id (16 hex digits); `persist` lives in raw 4 KB sectors of the area `board_build.filesystem_size = 32k` reserves before the EEPROM sector at the end of flash (`_FS_start`/`_FS_end`; sectors 0–2 for the device, 3–4 for the Wi-Fi settings), written with interrupts off and the other core idle, under a `FlashLock` that reading the BOOTSEL button takes too (else both cores can wait for each other with interrupts off). Watchdog 1 s (`rp2040.wdt_begin`). On the Pico 2 W the Arduino-Pico core lets Wi-Fi run only on core 0, and joining blocks it (`WiFi.beginNoBlock` still waits for the join, up to `setTimeout`), so core 1 (`setup1`/`loop1`, its own 8 KB stack) owns the device, pins and USB, and core 0 runs Wi-Fi, TCP (`WiFiServer`), mDNS (LEAmDNS) and the setup page (`WebServer`) in `src/wifi/`, the two linked by `osrp::Ring`s (`channels.hpp`). The Wi-Fi flow and page follow the ESP32 port; the setup button is BOOTSEL; the access point is `192.168.4.1` by `softAPConfig` (Arduino-Pico's default differs). The WiFi headers need `-Wno-overloaded-virtual`.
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

Raspberry Pi Pico 2 and Pico 2 W firmware: PlatformIO again (platform and Arduino-Pico pinned in `platformio.ini`; on the development machine already installed, so nothing is fetched):

```sh
cd pico2
pio run                      # build both environments
pio run -e pico2w -t upload  # flash over USB, or copy .pio/build/<env>/firmware.uf2 in BOOTSEL mode
```

`.github/workflows/ci.yml` runs on every push and pull request: the host tests (job `host`), the ESP32 firmware built in the `espressif/idf` image (jobs `firmware-esp32c3`, `firmware-esp32s3` and one per board) the Due firmware with PlatformIO (`firmware-arduino-due`) and the Pico 2 and Pico 2 W firmware (`firmware-pico2`, `firmware-pico2w`; UF2 files too), binaries kept as artifacts.

## Conventions

- Everything checked in is in English: code comments, docs, commit messages.
- Licence GPL-3.0-or-later (`LICENSE`); every source file starts with `SPDX-License-Identifier: GPL-3.0-or-later`.
- Versions follow SemVer 2.0.0 (`PROJECT_VER` in `esp32/CMakeLists.txt`, `OSC_VERSION` in `arduino-due/platformio.ini` and `pico2/platformio.ini`, kept equal); before 1.0.0 a breaking change raises MINOR.
- Commit messages follow Conventional Commits 1.0.0 (`feat`, `fix`, `docs`, `refactor`, `perf`, `test`, `build`, `ci`, `chore`, `style`); scopes: `core` (the OSRP core in `core/osrp`), `esp32` (the ESP-IDF firmware), `arduino-due` (the Arduino Due firmware), `pico2` (the Raspberry Pi Pico 2 and Pico 2 W firmware), `host` (host tests and simulator in `core/`).
- Test-driven: the core has no hardware code, so its behaviour is built test-first on the host. Only the ESP-IDF, Arduino and Arduino-Pico glue is tried on a board.
