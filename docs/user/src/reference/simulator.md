# Simulator osc_sim

`osc_sim` runs the OSC core on your computer, with simulated pins, so a
host can be tried without a board.

## Starting it

```
build/osc-host/osc_sim [port]
```

Build it as in [the host
tests](https://github.com/element54/firmware-osc/blob/main/docs/development/testing.md).
It then:

- runs the core on TCP port 7350 (or the one given);
- has simulated pins 1 to 16, named `GPIO1` to `GPIO16`;
- keeps two TCP connections at once (a third closes the oldest one that
  is not active);
- has OSC's radio settings and own operation;
- takes firmware images into memory; `RESTART` and `UPDATE APPLY` start
  it afresh, keeping what it stored.

## Commands

Typed into the simulator; outputs are printed as they change.

| Type | For |
| --- | --- |
| `p <pin>` | a car passing (the pin low for 3 ms) |
| `l <pin>`, `h <pin>` | set a pin low or high |
| `b` | a press on the board's button |
| `q` | quit |
| a line that begins with `C` or `A` | goes to the device as on a serial link, its checksum added; its answers are printed, e.g. `C1 HELLO 1` |

> **Note:** `UPDATE` works only so, over the serial link.

## With SlotPilot

Point a device of a SlotPilot track profile at it:

```json
"devices": [
  {"id": "osc", "name": "OSC", "main": true,
   "connection": {"kind": "osrp_tcp", "host": "127.0.0.1"}}
]
```

[SlotPilot](https://github.com/element54/slotpilot)'s connector has a test
against it, run by hand in a SlotPilot checkout, with the simulator
running and cars passing pin 4:

```
OSRP_SIM=127.0.0.1:7350 cargo test -p slotpilot-cc-osrp -- --ignored
```

> **Note:** The specification and its test vectors are what both sides
> must meet; this test is only a check.
