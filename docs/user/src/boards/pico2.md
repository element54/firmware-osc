# Raspberry Pi Pico 2 and Pico 2 W

This page lists the pins OSC offers on a Pico 2 or Pico 2 W, the ones it
keeps back, and what to mind when wiring them.

OSRP numbers them by GPIO and names them as printed on the board:
GP1–GP22 and GP26–GP28. Each is offered as input (with pull-up) or
output.

## Not offered

| Pin | Why |
| --- | --- |
| GP0 | OSRP has no pin 0. |
| GP23–GP25 and GP29 | Not on the board's pins: on the Pico 2 the power supply's mode, VBUS sense, the LED and VSYS sense; on the Pico 2 W the Wi-Fi chip, which also drives the LED. |

## Wiring

- **No pull-downs**: on the RP2350 an input with its internal pull-down
  on can stay high once driven high (erratum RP2350-E9). An input that
  needs one gets a resistor of 8.2 kΩ or less to ground.
- **3.3 V**: the Pico runs at 3.3 V. Its pins stand 5 V only while the
  board has power, so a sensor or button should not put more than 3.3 V
  on a pin.
- **Current**: a pin drives a few milliamps. Switch relays through a
  driver or a relay module made for 3.3 V logic.
- **Analog inputs**: GP26–GP28 are the analog inputs; OSRP uses them as
  digital pins.
- **Released pins**: a pin the controller lets go of is an input without
  pull.
