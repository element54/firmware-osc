# Tests on the host

The core is built test-first on the host: it has no hardware code, so its behaviour is tested there, against the test vectors of the OSRP specification. Only the glue of ESP-IDF, Arduino and Arduino-Pico in the ports is tried on a board.

- [Running the tests](#running-the-tests)
- [How the host tests and the simulator are built](#how-the-host-tests-and-the-simulator-are-built)
- [The OSRP test vectors](#the-osrp-test-vectors)
- [What CI runs](#what-ci-runs)
- [Trying a board](#trying-a-board)

## Running the tests

Needs CMake and a C++17 compiler. The test vectors come from the [OSRP specification](https://github.com/element54/osrp), a Git submodule at `osrp/`: clone with `--recurse-submodules`, or run `git submodule update --init` in a clone made without.

```sh
cmake -S host -B build/osc-host
cmake --build build/osc-host
ctest --test-dir build/osc-host --output-on-failure
```

The tests check the core (`lib/osc-core`) against the language-neutral [test vectors](https://github.com/element54/osrp/tree/main/test-vectors): the lines, and whole conversations with a host played line by line.

- Every conversation of the vectors meant for devices (`osrp/test-vectors/sessions`, `@for device`) is played to the core with all the directives the vectors' README defines, on the vectors' time model: connections over serial, TCP and Bluetooth LE, input levels, settings, flash work, restarts and a firmware image in memory.
- The test also checks that the first line of every response comes within 1 s and a tick at least every 250 ms.
- `-DOSRP_VECTORS_DIR=<folder>` tests against another checkout of the vectors ([below](#the-osrp-test-vectors)).

The simulator `osc_sim`, built with the tests, is described in the handbook: [Simulator osc_sim](../user/src/reference/simulator.md).

## How the host tests and the simulator are built

`host/` builds the core on the host with CMake (`add_subdirectory` of `lib/osc-core`):

- its tests against the test vectors: no test framework but its own `check.hpp`; fake pins, storage and updater shared with the simulator in `fakes/osc/fakes.hpp`; `tests/device_access.hpp` reaches the device's privates for tests;
- `osc_sim`, the core on TCP with simulated pins (Unix only).

### `tests/session_test.cpp`

It plays every conversation of `test-vectors/sessions` meant for devices to the core, with every directive of the vectors' README and their time model:

- steps of 1 ms with `poll`, `@at`;
- connections by name over serial, TCP and Bluetooth LE with `@connect`, `@disconnect`, `@vanish` and `@closed`;
- `@device`, `@pin`, `@power-on`, `@edge` as an edge, `@out` and `@own` checked on the fake pins, `@act`, `@setting`, `@change`, `@flash`, `@keep`, `@restart`, `@taken`, `@silence`, `@use`, `@end`;
- an image on a `MemoryUpdater`.

It checks every line it sends on each connection, the first line of each response within 1 s and a tick at least every 250 ms. ERR texts, `WAIT` lines and the vectors' ticks are not compared.

`-DOSRP_VECTORS_DIR=<folder>` tests against another checkout of the vectors, e.g. changes to the specification not yet in the submodule.

### Other tests

- `tests/device_test.cpp` covers what the vectors do not reach: the own operation, `Start`, requests, flash work, lost edges, takeover, settings ports.
- `tests/data/sha256.txt` has SHA-256 cases checked with Python.

### `osc_sim`

`osc_sim` keeps:

- two TCP connections;
- a serial link on stdin (lines beginning with `C` or `A`, the checksum added; `b` presses the board's button);
- the radio settings (with `RadioSettingsPort`);
- the own operation;
- an updater in memory.

## The OSRP test vectors

The vectors are in the submodule `osrp/test-vectors/` ([README](../../osrp/test-vectors/README.md)), MIT like the specification. Where a vector disagrees with the specification, the vector is wrong. The host tests read them from there (`OSRP_VECTORS_DIR` in `host/CMakeLists.txt`):

| File | What it holds |
| --- | --- |
| `crc.tsv` | Texts and their CRC-16/CCITT-FALSE checksums. |
| `lines.tsv` | Lines that must be read, with their parts, and lines that must be dropped, with the reason. |
| `sessions/` | Whole conversations between a host and a device, one per file; the format, the directives and the time model are in [its README](../../osrp/test-vectors/sessions/README.md). `tests/session_test.cpp` plays those meant for devices. |

A protocol change is made in the specification first, with its vectors ([core.md](core.md#the-osrp-specification)). To test the core against vectors not yet in the submodule, point the build at another checkout:

```sh
cmake -S host -B build/osc-host -DOSRP_VECTORS_DIR=$HOME/src/osrp/test-vectors   # a checkout of the specification
cmake --build build/osc-host
ctest --test-dir build/osc-host --output-on-failure
```

## What CI runs

`.github/workflows/ci.yml` runs on every push to a branch and every pull request. The release workflow calls it too (`workflow_call`; a version tag gets its CI there, not twice).

| Job | What it does |
| --- | --- |
| `host` | The host tests. |
| `handbook` | The handbook built and its links checked (with the submodule, which `docs/development/` links into): mdBook 0.5.4 and lychee 0.24.2, the same versions as `pages.yml`. |
| `firmware-esp32` | The ESP32 firmware built in the `espressif/idf` image: a matrix of ESP32-C3, ESP32-S3 and one entry per board; `idf.py … build merge-bin`, so `merged-binary.bin` too. |
| `firmware-platformio` | The PlatformIO firmware: a matrix of the Due's `due` and `due_update` and the Pico's `pico2` and `pico2w`; for the Pico `firmware.uf2`, `install.uf2` and `update.bin` too. |

- **Artifacts:** binaries are kept as artifacts, one per matrix entry; a missing file fails the upload.
- **Permissions:** it runs with `contents: read` only.
- **Concurrency:** a new push to a pull request cancels the run still going there; pushes never cancel or wait for one another. The concurrency group starts with a fixed `ci-`, since `github.workflow` in a called workflow is the caller's name.
- **Pinning:** its actions are pinned by commit SHA (the image by digest, PlatformIO by exact version), and Dependabot (`.github/dependabot.yml`) updates the actions monthly in one grouped PR.

How to build the same by hand is in [building.md](building.md); the release takes the artifacts ([releasing.md](releasing.md#what-the-release-workflow-does)).

## Trying a board

CI builds the firmware but runs none of it. What the host tests cannot reach, the SDK glue of each port, is tried by hand on a board:

1. flash it ([building.md](building.md));
2. connect a host over each transport the board has;
3. follow the handbook's pages for the board.

The handbook keeps how far each board is tested: [How far each board is tested](../user/src/reference/status.md). What is still to be proven on the Arduino Due is listed in [Firmware update and rollback](../user/src/using/update.md) and [Troubleshooting](../user/src/using/troubleshooting.md).
