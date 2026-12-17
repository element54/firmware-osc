# Layout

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
  ([testing.md](testing.md)).
- `ports/<maker>/<port>/`: the firmware for a chip or board, each with a
  README of its own.
- `docs/user/`: the user handbook, an mdBook; `docs/development/`: these notes for developers.
- `osrp/`: the [OSRP specification](https://github.com/element54/osrp) with
  its test vectors, a Git submodule (clone with `--recurse-submodules`, or
  run `git submodule update --init`).

The core has no hardware code and lives outside the ports, so other
chips and boards only need the glue: a new board goes into the port of its
chip where it can, a new port into `ports/`, in a folder of its maker.

## Ports

Ports live in `ports/<maker>/<port>/`, grouped by the maker of the board or chip: `espressif/esp32`, `arduino/due`, `raspberrypi/pico2`. A new board goes into the port of its chip where it can (e.g. a board choice in Kconfig), a new port into its maker's folder.
