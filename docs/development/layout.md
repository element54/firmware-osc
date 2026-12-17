# Layout

The folders of the repository, and where a new board or port goes. How the core works is in [core.md](core.md).

## Folders

| Folder | What it holds |
| --- | --- |
| `lib/osc-core/` | The OSC core in C++17 without hardware, shared by every port ([below](#the-core-libosc-core)). |
| `host/` | The tests of the core on the host and the simulator `osc_sim` ([testing.md](testing.md)). |
| `ports/<maker>/<port>/` | The firmware for a chip or board, each with a README of its own ([Ports](#ports)). |
| `docs/user/` | The user handbook, an mdBook. |
| `docs/development/` | These notes for developers. |
| `osrp/` | The [OSRP specification](https://github.com/element54/osrp) with its test vectors, a Git submodule (clone with `--recurse-submodules`, or run `git submodule update --init`). |

## The core: `lib/osc-core/`

The core is built in three ways: an ESP-IDF component to the ESP32 port, a PlatformIO library to the others, a plain CMake library on the host.

- **What the firmware hands it:** the host's lines, the input edges and the time (`osc::Device`).
- **What it reaches through the port:** the pins and the flash, through `osc::Hardware` and `osc::Storage`.
- **Connections:** the port opens and closes its connections (USB, TCP, Bluetooth LE) on it, and the device says which one is active.

What every port needs around it is there as well:

- bytes into lines (`osc::LineReader`);
- storage in pages of raw flash (`osc::PagedStorage`);
- a lock-free ring for input edges from an interrupt (`osc::Ring`);
- the settings of the radios (`osc::radio_settings`) and which radios to keep on while a connection is active (`osc::RadioPlan`);
- the name the device advertises;
- what every Bluetooth LE link shares (the service, the scan response, pieces of the MTU, when a host may pair).

## Ports

Ports live in `ports/<maker>/<port>/`, grouped by the maker of the board or chip: `espressif/esp32`, `arduino/due`, `raspberrypi/pico2`.

The core has no hardware code and lives outside the ports, so other chips and boards only need the glue:

- a new board goes into the port of its chip where it can (e.g. a board choice in Kconfig);
- a new port goes into `ports/`, in a folder of its maker.

How to do either is in [adding-a-port.md](adding-a-port.md).
