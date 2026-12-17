# Own operation: the track without a host

A controller runs the track by itself while no host (SlotPilot, say) has
configured it: it switches the track power on and lets the chaos buttons
switch it off and on again. So a track wired to OSC can be driven for
free practice without a computer, with the same buttons that stop a race.

## What it does

Every time a host configures the controller (OSRP `CFG END`), the
controller stores that configuration in its flash. Without a host it
runs the stored configuration:

- **Track power.** Every output of the configuration is track power,
  except those the host marked `chaos=0` (lamps, such as start lights):
  those stay off. "On" is the level opposite to the output's `off` level.
- **Chaos buttons.** Every input the host configured as a chaos input
  (`chaos=H` or `chaos=L`) toggles the track power: pressing it while the
  power is on switches it off; the next press, after it was released,
  switches it on again. A press counts once its debounce time has passed,
  as in a race. A switch that stays on counts once, when it is switched
  on.
- **Other inputs** are set up as configured (pull-up and so on) and do
  nothing else.
- **Pins the configuration leaves out** are not driven.

When it does this:

| Situation | Track power |
| --- | --- |
| The controller is switched on (power-up) with a stored configuration | on, unless a chaos button or switch is pressed at that moment (then off until the next press) |
| Any other start: the reset button (not on ESP32 boards, see below), `RESTART`, a firmware update, a crash, the watchdog, a brownout | off, until a chaos button is pressed |
| A host said `BYE` | off, until a chaos button is pressed |
| A host's configuration was ended at the controller (below) | off, until a chaos button is pressed |
| Never configured (new, or the flash was erased) | nothing is driven at all |

> **Note:** On ESP32 boards the reset (EN) button counts as switching on:
> the chip reports a reset from that pin as a power-on reset and cannot
> tell the two apart, so the track power comes on after it. The Pico 2
> and the Due tell their reset button apart from power-up.

## A host and the own operation

### When the host takes over

A host takes over as soon as its configuration comes into force
(`CFG END`):

- the outputs do what the host says;
- the chaos buttons only switch the power off, as OSRP says; switching
  it on again is the host's.

`HELLO` alone changes nothing: a host that only looks at the controller
leaves the own operation running, and reports `cfg=none`.

### When the host's configuration ends

The host's configuration ends, and the own operation comes back with
the track power off:

- when the host says `BYE` (SlotPilot does when it closes the track);
- when someone acts at the controller while no host is connected: a
  press on a chaos button, or a press on the board's button (BOOT on the
  ESP32, BOOTSEL on the Pico 2 and Pico 2 W; the Arduino Due has none),
  which counts as it is pressed, not at its release, also when it is
  held on to reset the settings. The press that ends it switches nothing
  on; the next press on a chaos button does.

> **Note:** A host whose connection broke does not end its
> configuration: the outputs stay as they were until it comes back, a
> chaos button is pressed or the controller restarts.

### The stored configuration

The configuration stored is always the latest one a host put in force,
so the own operation uses the same pins and buttons as the last race.
Configure the controller once with SlotPilot, and it can run on its own
from then on.

## Wiring

> **Warning:** The track power comes on by itself at power-up. Wire the
> track so that this is safe.

- Keep at least one chaos button within reach.
- Use outputs that hold the power off while the controller does not
  drive them (e.g. a resistor that holds a relay off), since a pin the
  controller lets go of is an input without pull.
- Mark lamps and other outputs that must not switch with the track power
  as `chaos=0` in the track's configuration.

How each board tells a power-up from another start:

| Board | Power-up is |
| --- | --- |
| ESP32-C3, ESP32-S3, Waveshare ESP32-S3-ETH-8DI-8RO | ESP-IDF's reset reason "power-on" |
| Raspberry Pi Pico 2 and Pico 2 W | the Arduino-Pico core's reset reason "power-on" |
| Arduino Due | the reset controller's "general reset" (the supply came on) |

- A USB cable that powers the board counts as switching it on.
- Flashing new firmware by cable erases the stored configuration on the
  Arduino Due (bossac erases the whole flash); on the ESP32 and the Pico
  it stays.
