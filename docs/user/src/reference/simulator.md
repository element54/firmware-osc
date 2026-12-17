# Simulator osc_sim

`build/osc-host/osc_sim [port]` (built as in [the host tests](https://github.com/element54/firmware-osc/blob/main/docs/development/testing.md)) runs the core on TCP port 7350 (or the one
given) with simulated pins (1 to 16, named `GPIO1` to `GPIO16`). It keeps two
TCP connections at once (a third closes the oldest one that is not
active), has OSC's radio settings and own operation, and takes firmware
images into memory; `RESTART` and `UPDATE APPLY` start it afresh, keeping
what it stored. Type `p <pin>` for a car passing (the pin low for 3 ms),
`l <pin>` and `h <pin>` to set a pin low or high, `b` for a press on the
board's button, `q` to quit; outputs are printed as they change. A line
typed that begins with `C` or `A` goes to the device as on a serial
link, its checksum added, and its answers are printed, e.g. `C1 HELLO 1`;
`UPDATE` works only so, over the serial link. Point a device of a SlotPilot
track profile at it:

```json
"devices": [
  {"id": "osc", "name": "OSC", "main": true,
   "connection": {"kind": "osrp_tcp", "host": "127.0.0.1"}}
]
```

[SlotPilot](https://github.com/element54/slotpilot)'s connector has a test
against it, run by hand in a SlotPilot checkout:
`OSRP_SIM=127.0.0.1:7350 cargo test -p slotpilot-cc-osrp -- --ignored`
with the simulator running and cars passing pin 4. The specification and its
test vectors are what both sides must meet; this test is only a check.
