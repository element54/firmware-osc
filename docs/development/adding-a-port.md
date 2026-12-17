# Adding a board or a port

A new board goes into the port of its chip where it can, a new port into `ports/`, in a folder of its maker ([layout.md](layout.md#ports)). The core has no hardware code, so a port is only the glue between the core and an SDK; logic that more than one port needs goes into the core, test-first ([core.md](core.md#where-the-core-is-built)).

## A board for an existing port

The ESP32 port shows the way: a board with inputs and outputs of its own is a choice in `ports/espressif/esp32/main/Kconfig.projbuild` (the `OSC_BOARD` choice), with a defaults file in `ports/espressif/esp32/boards/` that selects it, as the Waveshare ESP32-S3-ETH-8DI-8RO does ([port-esp32.md](port-esp32.md#pins-and-boards), [building.md](building.md#boards)). For the board:

- `board.cpp` gives the pins a track may use and the button; `board.hpp` gives its name, `OSC_BOARD_NAME` (at most 16 bytes), which the controller reports as `board=` and the image mark carries ([update.md](update.md#the-image-mark)), so that an update for another board is refused.
- Hardware the chip does not have on its own (an I/O expander, an Ethernet chip) is built only for the boards that select it, as `CONFIG_OSC_ETHERNET` is.
- CI builds every board: add an entry to the matrix of `firmware-esp32` (or `firmware-platformio`) in `.github/workflows/ci.yml`, and the board's files to the job `files` in `.github/workflows/release.yml` ([releasing.md](releasing.md#what-the-release-workflow-does)).

## A new port

A port does what the existing ones do around the core ([core.md](core.md#oscdevice), [port-esp32.md](port-esp32.md), [port-pico2.md](port-pico2.md), [port-arduino-due.md](port-arduino-due.md)):

- Link the core: an ESP-IDF component (`EXTRA_COMPONENT_DIRS`), a PlatformIO library (`library.json`, `lib_deps = osc-core=symlink://../../../lib/osc-core`) or a plain CMake library ([core.md](core.md#where-the-core-is-built)).
- Give the device its pins through `osc::Hardware` and its flash through `osc::Storage` (on a board without a key-value store, `osc::PagedStorage` over an `osc::Flash`), with the keys `name` and `own`, and `settings` for a port with settings.
- Stamp input edges in the interrupt and hand them to the loop through an `osc::Ring`; call `begin(now, Start)`, `edge()`, `poll()` and, after the port's own flash work, `edges_lost()`.
- Open and close the connections on the device (`opened`, `closed`, `receive`, `take_output`, `take_ended`) and carry out `take_request()` after sending.
- Read the version from `VERSION` (`ports/version.py` for a PlatformIO port) and embed the image mark if the port offers firmware update ([update.md](update.md)).
- Start every source, CMake and PlatformIO file with `SPDX-License-Identifier: MIT`, and list the SDK's code in the images in `THIRD-PARTY.md`, with its licence texts in `licenses/`.

Add a Conventional Commits scope for the port (`CLAUDE.md`, "Conventions") and a file for it in `docs/development/`, linked from the [index](README.md).

## The docs of a board

Every board has, in the user handbook (`docs/user/src/`, outline in `SUMMARY.md`):

- a page in `getting-started/` (flashing a release, the USB connection) and its pin table in `boards/`;
- a line in `getting-started/choosing-a-board.md` and in `reference/status.md` (how far it is tested), and its files in `reference/release-files.md`;
- what it does differently in the pages of `using/` (radios, the button, firmware update).

Building it from source goes into [building.md](building.md), and the root `README.md` lists it in a line.
