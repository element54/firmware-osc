# OSC on the Arduino Due

PlatformIO firmware on the Arduino core: pin edges stamped in the
interrupt, the native USB port, storage in flash, and in the build
`due_update` [firmware update over OSRP](../../../docs/update.md) through
the second flash bank. No Wi-Fi or Bluetooth.

## Building and flashing

Needs [PlatformIO](https://platformio.org/) (it fetches the toolchain and
the Arduino core on the first build):

```sh
cd ports/arduino/due
pio run                                       # build
pio run -t upload --upload-port /dev/ttyACM0  # flash
```

That is the default build, `due`, unchanged by the update work: linked
for `0x80000`, storage written through the ROM's IAP in the original
layout. A second build, `due_update`, adds
firmware update over OSRP; it is not yet tried on a board (see
[below](#firmware-update-build-due_update)).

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
a session starts only with a valid `HELLO`, and begins in the safe state
(as the Due starts) until the host sets the outputs. Closing the port, or
pulling the cable, does not by itself make the outputs safe: the
watchdog does, after the time the host configured (at most 60 s), so a
host that comes back in time can resume its session. The session ends with
`BYE`, a restart, or 60 s after the host's last line that counts (`INFO`
and a `HELLO` not answered `OK` do not count); until then another program on the same port gets `ERR held` for
its `HELLO`.

Keep the port at any baud rate but 1200: the Arduino core restarts the
Due into its ROM bootloader when the port is set to 1200 baud with DTR
low, and the firmware is gone until it is flashed again.

What the Due offers: `io` and `persist` (configuration and name kept in
flash), an event buffer of 256 events, no settings; the build
`due_update` adds `update` with `AUTH hmac` and `KEY` (below). Session
ids come from the chip's true random number generator. A hardware watchdog restarts the Due if its loop stops for a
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

## Flash layout

The SAM3X8E has 512 KB of flash in two banks of 256 KB (1024 pages of
256 bytes each): bank 0 at `0x80000`, bank 1 at `0xC0000`. The last 32
pages of bank 1 (`0xFE000`–`0xFFFFF`, 8 KB) hold what the Due stores:
`name` 1 page and `cfg` 31 in the default build; `name` 1, `key` 1,
`boot` and `boot2` 1 each (the trial after an update, kept twice) and
`cfg` 28 in the build `due_update`. No image ever reaches them.

## Firmware update (build `due_update`)

**Not yet tried on a board.** Everything below follows the SAM3X
datasheet and the Arduino core, but has to be proven on a Due first;
until then keep to the default build for a track.

```sh
pio run -e due_update                                       # build
pio run -e due_update -t upload --upload-port /dev/ttyACM0  # flash once, through the programming port
```

- **Flash it once with bossac** through the programming port. That erases
  the whole flash (what was stored, too: the host configures again) and
  writes bank 0. From then on, updates come over OSRP.
- The build is linked for address 0, where the chip shows the bank it
  boots (GPNVM bit 2), so the same image runs from either bank. It takes
  at most 992 pages (248 KB, `CAP update max=253952`). A plain Arduino
  build (linked for `0x80000`) is refused as an update, and so is an
  image without the image mark of `arduino-due`, which both builds carry
  ([docs/update.md](../../../docs/update.md#the-image-mark)). Only the
  board is checked, not the version: an older or the same version is
  taken too.
- An update writes the bank the Due does not run from, in blocks of 128
  bytes, checks the SHA-256, sets GPNVM2 to that bank and resets. The new
  firmware is on trial until it is kept: a host holds a session over USB
  for 30 s after a valid `HELLO` without a break and without a watchdog
  strike, or ends it with `BYE` after holding it at least 10 s (the rule
  of every port, the core's `osc::KeepRule`); `HELLO` and `INFO` say
  `trial=1` until then, `trial=0` from then on. Any start after its first
  one on trial, before it is kept, boots the old firmware again.
  While on trial, `UPDATE BEGIN` answers `ERR busy`: send `HELLO`
  first and keep the session. See [docs/update.md](../../../docs/update.md).
- **The key** (`KEY set`, only over the native USB port) is needed for
  every update. To clear a forgotten key, press RESET twice: the second
  press within 3 s of the start after the first. (Opening the programming
  port resets the Due too, and counts as a press.) The firmware stays.
  On trial after an update, the first press already falls back to the
  old firmware (any restart on trial does).

### Getting a Due back

The chip has no fallback of its own: it boots whatever bank GPNVM2 names.
An image that fails before it can count its starts leaves the Due
stuck in it, and so does an erased bank that GPNVM2 points at.

- **Programming port**: `pio run -e due_update -t upload` (or `pio run -t
  upload` for the default build). PlatformIO opens the port at 1200 baud,
  which makes the 16U2 press the chip's ERASE: that erases both banks and
  clears GPNVM1 (perhaps every GPNVM bit, not confirmed); bossac
  (PlatformIO's `tool-bossac`, BOSSA 1.7) then writes bank 0 and sets
  GPNVM1. Whether ERASE also clears GPNVM2 is not proven yet. If the Due
  stays dark after flashing, GPNVM2 still names bank 1, which ERASE
  emptied, and no firmware runs to help. The dependable way out is an SWD
  debugger clearing the bit, e.g. OpenOCD's `at91sam3 gpnvm clr 2`.
  Without one, the update build's image would have to go into both banks
  in the same SAM-BA session, since every 1200-baud touch presses ERASE
  again and empties bank 0 too: the usual upload without its reset
  (`-R`), then, without a new touch, `bossac --port=<port> -U false
  --offset=0x40000 -w -v -b .pio/build/due_update/firmware.bin -R` with a
  bossac that knows `--offset` (see `bossac --help`). Untried.
- **Native port at 1200 baud** (the Arduino core's way into SAM-BA): the
  update build clears GPNVM2 as well as GPNVM1 before resetting into
  SAM-BA, so bossac's image in bank 0 is the one booted. It looks for
  the request in its loop; should the Arduino core's own reset come first
  (250 ms later), GPNVM2 stays as it was: then as above.
