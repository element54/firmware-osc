# OSC on the Raspberry Pi Pico 2 and Pico 2 W

PlatformIO firmware on the Arduino-Pico core: pin edges stamped in the
interrupt, USB, storage in flash; on the Pico 2 W also
[Wi-Fi](../../../docs/wifi.md) with a setup access point, TCP on port 7350,
mDNS and [Bluetooth LE](../../../docs/bluetooth.md).

## Building and flashing

Needs [PlatformIO](https://platformio.org/). `platformio.ini` pins Max
Gerhardt's `raspberrypi` platform, which carries the
[Arduino-Pico](https://github.com/earlephilhower/arduino-pico) core, and
the core's release 6.0.0; PlatformIO fetches both, and the toolchain, on the
first build. Two environments: `pico2` (USB only) and `pico2w` (USB, Wi-Fi
and Bluetooth LE).

```sh
cd ports/raspberrypi/pico2
pio run                      # build both
pio run -e pico2w -t upload  # flash a Pico 2 W over USB (pico2 for a Pico 2)
```

Uploading over USB works while OSC runs (PlatformIO restarts the board
into its boot loader through the USB port). Or flash by hand: hold the
BOOTSEL button while plugging the board in, and copy
`.pio/build/pico2w/firmware.uf2` (or `pico2/…`) to the drive that appears;
CI keeps both UF2 files as artifacts. The Pico 2 firmware also runs on a
Pico 2 W, without Wi-Fi.

OSRP runs on the USB port (a CDC serial port; the baud rate is ignored).
Do not open it at 1200 baud: that is the signal to restart into the boot
loader for an upload.

The configuration and name live in a 32 KB area of flash that the firmware
never reaches; flashing new firmware, by upload or UF2 file, leaves them
(and the Wi-Fi settings and Bluetooth bonds) alone.

The BOOTSEL button (Pico 2 W): a short press lets a Bluetooth host pair,
holding it 5 seconds forgets the Wi-Fi network and the Bluetooth bonds.

## Pins

OSRP numbers them by GPIO and names them as printed on the board: GP1–GP22
and GP26–GP28. Each is offered as input (with pull-up) or output. Not
offered: GP0 (OSRP has no pin 0), and GP23–GP25 and GP29, which are not on
the board's pins (on the Pico 2 the power supply's mode, VBUS sense, the
LED and VSYS sense; on the Pico 2 W the Wi-Fi chip, which also drives the
LED).

- No pull-downs: on the RP2350 an input with its internal pull-down on can
  stay high once driven high (erratum RP2350-E9). An input that needs one
  gets a resistor of 8.2 kΩ or less to ground.
- The Pico runs at **3.3 V**: its pins stand 5 V only while the board has
  power, so a sensor or button should not put more than 3.3 V on a pin.
- A pin drives a few milliamps: switch relays through a driver or a relay
  module made for 3.3 V logic.
- GP26–GP28 are the analog inputs; OSRP uses them as digital pins.
