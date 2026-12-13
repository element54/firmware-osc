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

Every conversation of the vectors meant for devices
(`osrp/test-vectors/sessions`, `@for device`) is played to the core with
all the directives the vectors' README defines: connections over serial,
TCP and Bluetooth LE, settings, nonces, restarts and a firmware image in
memory. `-DOSRP_VECTORS_DIR=<folder>` tests against another checkout of
the vectors.

`build/osc-host/osc_sim [port]` runs the core on TCP port 7350 (or the one
given) with simulated pins (1 to 16, named `GPIO1` to `GPIO16`). It keeps two
TCP connections at once (a third closes the oldest one that is not
active), has OSC's radio settings and takes firmware images into memory;
`RESTART` and `UPDATE APPLY` start it afresh, keeping what it stored. Type
`p <pin>` for a car passing (the pin low for 3 ms), `l <pin>` and
`h <pin>` to set a pin low or high, `q` to quit; outputs the host switches
are printed. A line typed that begins with `C` goes to the device as on a
serial link and its answers are printed, e.g. `C1 HELLO 1` and then
`C2 KEY set <64 hex digits>`, which the device takes only over a serial
link. Point a SlotPilot track profile at it:

```json
"controller": {"kind": "osrp_tcp", "host": "127.0.0.1"}
```

[SlotPilot](https://github.com/element54/slotpilot)'s connector has a test
against it, run by hand in a SlotPilot checkout:
`OSRP_SIM=127.0.0.1:7350 cargo test -p slotpilot-cc-osrp -- --ignored`
with the simulator running and cars passing pin 4. The specification and its
test vectors are what both sides must meet; this test is only a check.
