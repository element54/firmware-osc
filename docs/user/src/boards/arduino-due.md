# Arduino Due

This page lists the pins OSC offers on an Arduino Due, the ones it keeps
back, and what to mind when wiring them.

OSRP numbers them as the Arduino does and names them so: D2–D53, and
A0–A11 as 54–65. Each is offered as input (with pull-up; the chip has no
pull-downs) or output.

## Not offered

- D0 and D1: the programming port's serial line.
- DAC0 and DAC1, CANRX and CANTX.

## Wiring

> **Warning:** The Due runs at **3.3 V and its pins are not 5 V
> tolerant**: a sensor or button must not put more than 3.3 V on a pin.

- **Current**: a pin drives only a few milliamps. Switch relays through a
  driver or a relay module made for 3.3 V logic.
- **Pins with parts on the board**: D13 carries the on-board LED; D20
  and D21 (SDA, SCL) have 1.5 kΩ pull-ups to 3.3 V on the board.
- **Released pins**: a pin the Due lets go of is an input without
  pull-up.
