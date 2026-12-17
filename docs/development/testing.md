# Tests on the host

Needs CMake and a C++17 compiler. The test vectors come from the
[OSRP specification](https://github.com/element54/osrp), a Git submodule at
`osrp/`: clone with `--recurse-submodules`, or run
`git submodule update --init` in a clone made without.

```sh
cmake -S host -B build/osc-host
cmake --build build/osc-host
ctest --test-dir build/osc-host --output-on-failure
```

The tests check the core (`lib/osc-core`) against the language-neutral
[test vectors](https://github.com/element54/osrp/tree/main/test-vectors):
the lines, and whole conversations with a host played line by line.

Every conversation of the vectors meant for devices
(`osrp/test-vectors/sessions`, `@for device`) is played to the core with
all the directives the vectors' README defines, on the vectors' time
model: connections over serial, TCP and Bluetooth LE, input levels,
settings, flash work, restarts and a firmware image in memory. The test
also checks that the first line of every response comes within 1 s and
a tick at least every 250 ms. `-DOSRP_VECTORS_DIR=<folder>` tests against another checkout of
the vectors.

The simulator `osc_sim`, built with the tests, is described in the handbook: [Simulator osc_sim](../user/src/reference/simulator.md).

## How the host tests and the simulator are built

`host/` builds the core on the host with CMake (`add_subdirectory` of `lib/osc-core`): its tests against the test vectors (no test framework but its own `check.hpp`; fake pins, storage and updater shared with the simulator in `fakes/osc/fakes.hpp`; `tests/device_access.hpp` reaches the device's privates for tests) and `osc_sim`, the core on TCP with simulated pins (Unix only). `tests/session_test.cpp` plays every conversation of `test-vectors/sessions` meant for devices to the core with every directive of the vectors' README and their time model (steps of 1 ms with `poll`, `@at`; connections by name over serial, TCP and Bluetooth LE with `@connect`, `@disconnect`, `@vanish` and `@closed`; `@device`, `@pin`, `@power-on`, `@edge` as an edge, `@out` and `@own` checked on the fake pins, `@act`, `@setting`, `@change`, `@flash`, `@keep`, `@restart`, `@taken`, `@silence`, `@use`, `@end`; an image on a `MemoryUpdater`; ERR texts, `WAIT` lines and the vectors' ticks not compared) and checks every line it sends on each connection, the first line of each response within 1 s and a tick at least every 250 ms; `-DOSRP_VECTORS_DIR=<folder>` tests against another checkout of the vectors, e.g. changes to the specification not yet in the submodule. `tests/device_test.cpp` covers what the vectors do not reach (the own operation, `Start`, requests, flash work, lost edges, takeover, settings ports). `tests/data/sha256.txt` has SHA-256 cases checked with Python. `osc_sim` keeps two TCP connections, a serial link on stdin (lines beginning with `C` or `A`, the checksum added; `b` presses the board's button), the radio settings (with `RadioSettingsPort`), the own operation and an updater in memory.
