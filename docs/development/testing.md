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
