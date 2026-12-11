# OSC on the Arduino Due

PlatformIO firmware on the Arduino core: pin edges stamped in the
interrupt, the native USB port, storage in flash. No Wi-Fi or Bluetooth.

## Building and flashing

Needs [PlatformIO](https://platformio.org/) (it fetches the toolchain and
the Arduino core on the first build):

```sh
cd ports/arduino/due
pio run                                       # build
pio run -t upload --upload-port /dev/ttyACM0  # flash
```

The Due has two USB ports, and each has a job:

- **Programming port** (next to the power jack): only for flashing, with
  `bossac` through `pio run -t upload`. Opening it resets the Due, so it
  carries no OSRP.
- **Native USB port**: OSRP. Opening it does not reset the board, so a host
  that lost the connection for a moment carries on where it was. The
  firmware itself provides the port, so it is gone while the Due
  restarts. Point SlotPilot's `osrp_serial` at this port.

Flashing erases the whole flash, and with it the configuration and name
stored there; the host sends the configuration again when it next
connects.

## The USB connection

The native USB port is one serial connection, open while the host has the
port set up. As OSRP asks, the Due answers `INFO` on it at any time, but
a session starts only with a valid `HELLO`, which puts the outputs in
their safe state until the host sets them again. Closing the port, or
pulling the cable, does not by itself make the outputs safe: the
watchdog does, after the time the host configured, so a host that comes
back in time can resume its session. A new program on the same port
takes over with its `HELLO`.

Keep the port at any baud rate but 1200: the Arduino core restarts the
Due into its ROM bootloader when the port is set to 1200 baud with DTR
low, and the firmware is gone until it is flashed again.

What the Due offers: `io` and `persist` (configuration and name kept in
flash), an event buffer of 256 events, no settings, no key and no
firmware update yet. Session ids come from the chip's true random number
generator. A hardware watchdog restarts the Due if its loop stops for a
second.

## Pins

OSRP numbers them as the Arduino does and names them so: D2–D53, and
A0–A11 as 54–65. Each is offered as input (with pull-up; the chip has no
pull-downs) or output. Not offered: D0 and D1 (the programming port's
serial line), DAC0 and DAC1, CANRX and CANTX.

- The Due runs at **3.3 V and its pins are not 5 V tolerant**: a sensor or
  button must not put more than 3.3 V on a pin.
- A pin drives only a few milliamps: switch relays through a driver or a
  relay module made for 3.3 V logic.
- D13 carries the on-board LED; D20 and D21 (SDA, SCL) have 1.5 kΩ
  pull-ups to 3.3 V on the board.
