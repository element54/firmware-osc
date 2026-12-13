# OSC on the Raspberry Pi Pico 2 and Pico 2 W

PlatformIO firmware on the Arduino-Pico core: pin edges stamped in the
interrupt, USB, storage in flash, [firmware update over
OSRP](../../../docs/update.md) with two partitions; on the Pico 2 W also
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

Each build makes these files in `.pio/build/<env>/` (`pico2` or `pico2w`;
CI keeps them as artifacts):

| File | What for |
| --- | --- |
| `install.uf2` | Once per board: the partition table and the firmware. |
| `update.bin` | The update image a host sends over OSRP (`UPDATE`): `firmware.bin` flagged "try before you buy", the only file with the flag. Not for flashing by hand. |
| `firmware.uf2`, `firmware.bin` | The firmware to flash by hand (BOOTSEL drive, `pio run -t upload`), with or without the table; not flagged. |

The flash holds two partitions, A and B, for two firmware images, and the
area for what survives a restart outside both (below). The first
installation on a board (no partition table yet) is **`install.uf2`
once**: hold the BOOTSEL button while plugging the board in, and copy
`install.uf2` to the drive that appears. It writes the partition table
and the firmware into partition A, and leaves the stored configuration,
name, key and Bluetooth bonds alone. Without the table the firmware still
runs, but offers no update.

After that, update over OSRP (below), or flash by hand: `pio run -t
upload` (works while OSC runs: PlatformIO restarts the board into its
boot loader through the USB port, then `picotool load -x` writes
`firmware.bin`), or copy `firmware.uf2` to the BOOTSEL drive. Both ask the
boot ROM where the image goes: on a board with the table, the partition
that would not start now (the other one of A and B); then a flash update
boot starts it. Flashed by hand, the firmware is not on trial: it is kept
at once, and the copy before it is gone from then on (the boot ROM erases
its first sector when the new one is in B; one in A starts before an
equal one in B). On a board without the table, both write the firmware to
the start of flash as before.

The Pico 2 firmware also runs on a Pico 2 W, without Wi-Fi; an update
takes only an image for the board the running firmware was built for.

OSRP runs on the USB port (a CDC serial port; the baud rate is ignored).
Do not open it at 1200 baud: that is the signal to restart into the boot
loader for an upload.

The configuration, name, settings and key live in a 32 KB area of flash
outside both partitions; flashing new firmware, by update, upload or UF2
file, leaves them (and the Bluetooth bonds) alone. Its eight 4 KB sectors:
0 the name, 1–2 the configuration, 3 the settings, 4 the key, 5–6 the
Bluetooth bonds (Pico 2 W), 7 free.

## Firmware update

Both boards offer OSRP's `update` (section 8 of OSRP; the host's side in
[docs/update.md](../../../docs/update.md)): images up to 2024 KB (a
partition; the Pico 2 W's firmware is about 560 KB, the Pico 2's about
110 KB), in blocks of 128 bytes. An update needs the key (below), set over
USB with `KEY set`.

- `UPDATE BEGIN` erases the first sector of the partition the firmware
  does not run from; each further sector is erased when the first block
  for it comes (up to 0.4 s). The image's first sector stays in memory
  until `APPLY`, so the partition never holds an image that could start
  before it was checked.
- `UPDATE APPLY` checks the image once more: an RP2350 Arm image, flagged
  "try before you buy" (`update.bin`, not `firmware.bin`), built for this board (`pico2` or `pico2w`,
  as its image mark says, [docs/update.md](../../../docs/update.md#the-image-mark);
  else `ERR update_failed`). Then the outputs go to their safe levels, and
  0.5 s later the board restarts into the new image.
- The boot ROM starts the new firmware on trial. It keeps itself once a
  host has worked with it: held a session (a valid `HELLO`, over any
  link) for 30 seconds without a break (a line at least every 2 seconds)
  and without a watchdog strike, or ended a session cleanly with `BYE`.
  A strike or a break starts the 30 seconds again (the core's
  `osc::KeepRule`, as on the ESP32). Then it logs `new
  firmware kept` (on the session, if one is still open). A restart before
  that (power, a crash, the watchdog, `RESTART`, the button) starts the
  firmware from before again, which stays in its partition until the new
  one is kept.
- While the running firmware is still on trial (`trial=1` in `HELLO` and
  `INFO`; `trial=0` once kept), `UPDATE BEGIN` is refused (`ERR busy`):
  the other partition holds the firmware to fall back on.

The flash (4 MB): the partition table at 0 (8 KB), partition A from
0x002000 and B from 0x1FC000 (2024 KB each), 4 KB free, the reserved area
at 0x3F7000 (32 KB), and Arduino-Pico's EEPROM sector (unused) at the end
(`partitions.json`, `src/flash_storage.hpp`).

## Settings and key

The Pico 2 W offers OSRP's `settings` with OSC's radio settings, all
`auth=1` and taking effect after a restart (`RESTART`): `radios` (`wifi`,
`ble`; USB always works), `wifi_ssid` and `wifi_password` (a secret: set
it over USB or Bluetooth LE, never over TCP). The Pico 2 has no settings.

Changing settings, updating the firmware and `BOOTLOADER` over OSRP
need a key, set with `KEY set` over USB only (both boards; an update
also needs the partition table).

`BOOTLOADER` (OSRP section 8, with a proof) puts the outputs in their
safe state and, 500 ms after the response, restarts the board into the
boot ROM's USB drive, as if BOOTSEL had been held at power-up: a host can
then copy a `.uf2` without anyone pressing the button. The firmware
starts again at the next power-up or once a new image is copied.

At the device itself no proof is needed:

- Pico 2 W: the [setup page](../../../docs/wifi.md) sets the Wi-Fi
  network and password; it is served only while the setup access point
  is open, and only to requests sent to its address from its own subnet
  (not the joined network's);
- Pico 2 W: the BOOTSEL button: a short press lets a Bluetooth host pair
  for two minutes; holding it 5 seconds forgets the Wi-Fi network,
  switches every radio on again (`radios`), clears the key (a forgotten
  key, section 7.2 of OSRP), forgets the Bluetooth bonds and restarts;
- Pico 2: holding the BOOTSEL button 5 seconds clears the key.

## Radios during a session (Pico 2 W)

While a host holds a session, the radios it does not use are off, so
nobody else reaches the controller to stop a race: over USB Wi-Fi and
Bluetooth LE are off, over TCP Bluetooth LE, over Bluetooth LE Wi-Fi.
30 seconds after the session ends (`BYE`, or 60 seconds without a line
from its host that counts, `INFO` and a refused `HELLO` not; a broken connection leaves the session to be resumed) they
come back, so the same host can return; joining the network again then takes a
few seconds and blocks core 0, Bluetooth LE and the button with it, for up
to 20 seconds (Arduino-Pico's Wi-Fi joins only blocking, and gives up on a
network once its time-out runs out, so a shorter one would lose slow
networks). A connection over a radio that is off is refused, also one that
Bluetooth LE takes while core 0 is blocked. Radios left out of `radios` stay off. TCP takes two
connections at once (a third closes the oldest one that is not active),
Bluetooth LE two links, so a host can ask `INFO` while another holds the
controller; while both are taken, the oldest one that is not active is
disconnected 10 seconds after it subscribed, so a slot comes free for
the session's host at least every 10 seconds (BTstack takes no third link
to make room with at once); a stranger who reconnects at once can still
win it ([docs/bluetooth.md](../../../docs/bluetooth.md)). USB always works.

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
