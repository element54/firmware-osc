# Tests and simulator on the host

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

`build/osc-host/osc_sim [port]` runs the core on TCP port 7350 (or the one
given) with simulated pins (those an ESP32-C3 offers a track). Type
`p <pin>` for a car passing (the pin low for 3 ms), `l <pin>` and
`h <pin>` to set a pin low or high, `q` to quit; outputs the host switches
are printed. Point a SlotPilot track profile at it:

```json
"controller": {"kind": "osrp_tcp", "host": "127.0.0.1"}
```

[SlotPilot](https://github.com/element54/slotpilot)'s connector has a test
against it, run by hand in a SlotPilot checkout:
`OSRP_SIM=127.0.0.1:7350 cargo test -p slotpilot-cc-osrp -- --ignored`
with the simulator running and cars passing pin 4. The specification and its
test vectors are what both sides must meet; this test is only a check.
