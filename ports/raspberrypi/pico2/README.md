# OSC on the Raspberry Pi Pico 2 and Pico 2 W

PlatformIO firmware on the Arduino-Pico core: pin edges stamped in the
interrupt, USB, storage in flash, [firmware update over
OSRP](../../../docs/update.md) with two partitions, and the [own
operation](../../../docs/own-operation.md) without a host; on the Pico 2 W
also [Wi-Fi](../../../docs/wifi.md) with a setup access point, TCP on port
7350, mDNS and [Bluetooth LE](../../../docs/bluetooth.md).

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
CI keeps them as artifacts, and a release has them as
`osc-<version>-<board>-install.uf2`, `…-update.bin` and
`osc-<version>-<board>.uf2`):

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
name, settings and Bluetooth bonds alone. This is also how a board with
firmware from before the simplified OSRP moves to this one. Without the table the firmware still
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

The own operation's configuration, the name and the settings live in a
32 KB area of flash outside both partitions; flashing new firmware, by
update, upload or UF2 file, leaves them (and the Bluetooth bonds) alone.
Its eight 4 KB sectors: 0 the name, 1–2 the configuration, 3 the
settings, 4 the key of earlier firmware (erased at the start), 5–6 the
Bluetooth bonds (Pico 2 W), 7 free.

Flash writes stop both cores and every interrupt for a moment: input
edges meanwhile are missed, so the controller reads its inputs again
after each write. The watchdog (1 s) restarts the board if it hangs.

## Firmware update

Both boards offer OSRP's `update` (section 8 of OSRP; the host's side in
[docs/update.md](../../../docs/update.md)): images up to 2024 KB (a
partition; the Pico 2 W's firmware is about 560 KB, the Pico 2's about
110 KB), in blocks of 128 bytes, over USB only.

- `UPDATE BEGIN` erases the first sector of the partition the firmware
  does not run from; each further sector is erased when the first block
  for it comes (up to 0.4 s). The image's first sector stays in memory
  until `APPLY`, so the partition never holds an image that could start
  before it was checked.
- `UPDATE APPLY` checks the image once more: an RP2350 Arm image, flagged
  "try before you buy" (`update.bin`, not `firmware.bin`), built for this board (`pico2` or `pico2w`,
  as its image mark says, [docs/update.md](../../../docs/update.md#the-image-mark);
  else `ERR update_failed`). 0.5 s later the board restarts into the new
  image.
- The boot ROM starts the new firmware on trial. It is kept at the first
  line 60 seconds after the `HELLO` of a host still active, over any
  link (`KEPT`). A restart before that (power, a crash, the watchdog,
  `RESTART`) starts the firmware from before again, which stays in its
  partition until the new one is kept.
- While the running firmware is still on trial (`trial=1` in `HELLO`;
  `trial=0` once kept), `UPDATE BEGIN` is refused (`ERR busy`): the other
  partition holds the firmware to fall back on.

The flash (4 MB): the partition table at 0 (8 KB), partition A from
0x002000 and B from 0x1FC000 (2024 KB each), 4 KB free, the reserved area
at 0x3F7000 (32 KB), and Arduino-Pico's EEPROM sector (unused) at the end
(`partitions.json`, `src/flash_storage.hpp`).

## Settings and the button

The Pico 2 W offers OSRP's `settings` with OSC's radio settings, all
taking effect after a restart (`RESTART`): `radios` (`wifi`, `ble`; USB
always works), `wifi_ssid` and `wifi_password` (a secret, never sent by
the controller). The Pico 2 has no settings.

At the device itself:

- Pico 2 W: the [setup page](../../../docs/wifi.md) sets the Wi-Fi
  network and password; the setup access point opens only while no
  network is set, and the page is served only to requests sent to its
  address from its own subnet (not the joined network's);
- the BOOTSEL button: a press is an action at the controller as it is
  pressed, not at its release (while a host's configuration is in force
  and no host is connected, it ends that configuration and switches the
  outputs off; [own operation](../../../docs/own-operation.md)), and on
  the Pico 2 W also lets a Bluetooth host pair for two minutes; on the
  Pico 2 W, holding it 5 seconds (the press counted already) forgets the
  Wi-Fi network, switches every radio on again (`radios`), forgets the
  Bluetooth bonds and restarts.

## Radios while a host is connected (Pico 2 W)

While a connection is active, the radios it does not use are off, so
nobody else reaches the controller to stop a race: over USB Wi-Fi and
Bluetooth LE are off, over TCP Bluetooth LE, over Bluetooth LE Wi-Fi.
30 seconds after no connection is active any more (`BYE`, or the
connection closed) they come back, so the same host can return; joining
the network again then takes a few seconds and blocks core 0, Bluetooth
LE and the button with it, for up to 20 seconds (Arduino-Pico's Wi-Fi
joins only blocking, and gives up on a network once its time-out runs
out, so a shorter one would lose slow networks). A lost network is tried
again every 30 seconds while no Bluetooth host is connected. A
connection over a radio that is off is refused, also one that Bluetooth
LE takes while core 0 is blocked. Radios left out of `radios` stay off.
TCP takes two connections at once (a third closes the oldest one that is
not active), Bluetooth LE two links; while both are taken, the oldest
one that is not active is disconnected 10 seconds after it subscribed,
so a slot comes free for a host at least every 10 seconds (BTstack takes
no third link to make room with at once); a stranger who reconnects at
once can still win it ([docs/bluetooth.md](../../../docs/bluetooth.md)).
USB always works.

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
- A pin the controller lets go of is an input without pull.
