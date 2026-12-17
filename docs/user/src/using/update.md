# Firmware update over OSRP

A host such as SlotPilot updates a controller's firmware over a USB cable
(OSRP section 8, capability `update`): `UPDATE BEGIN`, the image in
blocks, `UPDATE END` checks it and `UPDATE APPLY` starts it. TCP and
Bluetooth LE refuse it (`ERR unsupported`), so that nobody replaces the
firmware from afar. The controller writes the new image beside the
firmware it runs and switches only after checking it; if the new
firmware does not start, the old one starts again. A board offers it when
its port lists the capability `update` in `CAPS` (with `max`, the largest
image it takes). Each port says below what it writes where and what
happens when a new firmware does not start.

## What the host sends

1. Check the image is for the board: `HELLO` says `board=`, the image
   says its board too (below, "The image mark"). Each port names the file
   to send.
2. End a configuration in force with `BYE` and greet the controller
   again: while one is in force, `UPDATE BEGIN` answers `ERR busy`.
3. Send it, every line over USB:

   ```
   UPDATE BEGIN size=<bytes> sha256=<hex>            → OK chunk=<bytes>
   UPDATE DATA <offset> <Base64 of chunk bytes>      → OK   (every block, in order)
   UPDATE END                                        → OK   (every byte there, SHA-256 right)
   UPDATE APPLY                                      → OK   (then the restart)
   ```

   Blocks come in order, each once: `offset` is where the block before
   ended. `END` reads the whole image back for its SHA-256 and takes a
   few seconds on a large one: it sends `WAIT` first, and meanwhile the
   controller takes acknowledgements and answers a refused `HELLO`, and
   drops other commands. A valid `HELLO`, `BYE` or the end of the
   connection drops the update, and so does any refused `UPDATE` line.
   After `APPLY` the controller lets go of its outputs and restarts into
   the new firmware, which reports its new `fw` and `boot`, and
   `trial=1`, in `HELLO`.
4. Greet it at once (a valid `HELLO`) and send `START`, keep the
   connection, send a line (e.g. `PING`) a little more than 60 seconds
   after the `HELLO` was answered, and wait for the event `KEPT`: the
   controller has kept the new firmware.

## The image mark

Every image of the ESP32-C3, the ESP32-S3, the Pico 2, the Pico 2 W and
the Arduino Due (all builds) carries a mark of 48 bytes, once, at an offset that is a
multiple of 4, so that a host can check the board and show the version
before it sends an image:

| Bytes | Field | Holds |
| --- | --- | --- |
| 0–15 | magic | `7F` `OSC image mark` `03` (16 bytes) |
| 16–31 | board | the board as `HELLO` sends it in `board=`, zero-padded |
| 32–47 | version | the firmware version as `HELLO` sends it in `fw=`, zero-padded |

A text of 16 bytes has no terminating zero. The magic occurs nowhere
else in an image: a host searches for it, takes an image only with
exactly one mark, and compares the board with the device's `board=`.
The device checks it again at `UPDATE APPLY`: an image without the mark,
with the magic twice or for another board is refused (`ERR
update_failed`). Boards are `esp32c3`, `esp32s3`, `esp32-s3-8di-8ro`
(the Waveshare ESP32-S3-ETH-8DI-8RO), `pico2`, `pico2w` and
`arduino-due`.

The magic's last byte was `02` for the firmware before it spoke the
simplified OSRP. A host that knows only `02` refuses the images of this
firmware, since it could not talk to them after the update: move a
controller to this firmware by cable (each port's README says how), and
update it over OSRP from then on.

## Keeping the new firmware

A new firmware starts on trial. Every port keeps it by OSRP's rule,
which the core carries out: at the first valid line from the host that
comes 60 seconds or more after a valid `HELLO`, on the connection of that
`HELLO`, which must have stayed active since (no `BYE`, no break, no
`HELLO` on another connection). The controller then buffers the event
`KEPT <time>`. Not at `HELLO` already, so that a firmware that fails
shortly after (a crash, a hang, a link that breaks) still falls back.
Until it is kept, `HELLO` reports `trial=1`, any restart starts the old
firmware again, and `UPDATE BEGIN` answers `ERR busy`: the place the new
image would go holds the firmware to fall back on. From the moment it is
kept, `HELLO` reports `trial=0`. Should keeping it fail (the flash
refuses), the controller sends no `KEPT` but a log line, does not try
again until it restarts, and stays on trial (`trial=1`): the host sees
no `KEPT` and reports it, as OSRP asks.

Never update a controller while a race runs: the configuration must be
ended first anyway.

## ESP32-C3 and ESP32-S3

The [ESP32 port](https://github.com/element54/firmware-osc/blob/main/docs/development/port-esp32.md#firmware-update) uses ESP-IDF's two
app slots and its bootloader's rollback. The image is `build/osc.bin` of
an ESP-IDF build of this firmware for the same chip and board (in a
release `osc-<version>-<board>-update.bin`).

### In short

Capability `update` (OSRP section 8; [firmware update](#what-the-host-sends)):
a host sends `build/osc.bin` over USB (not over TCP or Bluetooth LE) in
blocks of 160 bytes into the app slot the firmware does not run from.
`UPDATE APPLY` refuses an image for another chip or board (its image
mark names the board as `board=` does: `esp32c3`, `esp32s3` or
`esp32-s3-8di-8ro`) and one ESP-IDF finds broken; otherwise the controller restarts into it. The new firmware
starts on trial and is kept at the first line 60 seconds after the
`HELLO` of a host still active (`KEPT`); every reset before that (power,
a crash, the watchdog, the button, the setup page) goes back to the old
firmware (ESP-IDF's bootloader rollback), and it refuses an update
meanwhile (`UPDATE BEGIN` answers `ERR busy`). `HELLO` says `trial=1`
while it is on trial, `trial=0` once kept.

A controller running firmware from before the simplified OSRP is moved
to this firmware by cable (`idf.py flash`, or esptool as in
[firmware update](#esp32-c3-and-esp32-s3)); the
settings, the name and the Bluetooth bonds stay.

### In detail

**Two app slots.** The flash holds two app slots (`ota_0`, `ota_1`, 1984 KB
each, `partitions.csv`) and `otadata`, which says which one starts. An
update goes to the slot the firmware does not run from, in blocks of 160
bytes; each 4 KB flash sector is erased when the first block reaches it.
`APPLY` refuses (`update_failed`, the old firmware stays) an image for
another chip (the image header's chip id), an image that is no OSC
firmware (the project name in ESP-IDF's app description) and one whose
image mark is missing or names another board (above, e.g. `esp32c3` or
`esp32-s3-8di-8ro`), then ESP-IDF checks the image itself (segments,
checksum, SHA-256, chip revision).

**Rollback.** A new firmware starts on trial and is kept by the rule
above (a host active over USB, TCP or Bluetooth LE for 60 seconds after
its `HELLO`), marking itself valid for ESP-IDF's bootloader. Until then
every reset (power off and on, a crash, the watchdog, the button, the
setup page) starts the old firmware again, and `UPDATE BEGIN` is refused
(`ERR busy`: the other slot holds the old firmware). So a firmware that
no host can talk to, or that fails soon after, is gone after one power
cycle. The next host after a rollback gets a debug line naming the
firmware that was not kept, once. Settings, bonds, the own operation's
configuration and the name live in NVS, not in the slots: the old
firmware finds them as the new one left them.

**Once by cable.** The first installation goes by cable: the bootloader,
the partition table, `otadata` and the app, as `idf.py flash` does:

```sh
idf.py -p /dev/ttyACM0 flash
```

or, in the folder of the files of a CI build or of a release's
`osc-<version>-<board>-parts.zip` unpacked (`flash_args`, `osc.bin`,
`ota_data_initial.bin`, `bootloader/`, `partition_table/`):

```sh
python -m esptool --chip esp32c3 write-flash @flash_args   # or esp32s3
```

Flashing like this again later leaves NVS alone, so the settings, the
stored configuration and the Bluetooth bonds stay (`erase-flash` would clear them with the
whole flash, and so does a release's `osc-<version>-<board>-full.bin`, the
same files merged into one image for offset 0, since it covers NVS too). The app starts in `ota_0`. A controller whose partition table was
not flashed has no second slot and offers no `update`.

## Raspberry Pi Pico 2 and Pico 2 W

The [Pico port](https://github.com/element54/firmware-osc/blob/main/docs/development/port-pico2.md#firmware-update) uses the RP2350's
partitions and its boot ROM's "try before you buy":

### In short

Both boards offer OSRP's `update` (section 8 of OSRP; the host's side in
[what the host sends](#what-the-host-sends)): images up to 2024 KB (a
partition; the Pico 2 W's firmware is about 560 KB, the Pico 2's about
110 KB), in blocks of 128 bytes, over USB only.

- `UPDATE BEGIN` erases the first sector of the partition the firmware
  does not run from; each further sector is erased when the first block
  for it comes (up to 0.4 s). The image's first sector stays in memory
  until `APPLY`, so the partition never holds an image that could start
  before it was checked.
- `UPDATE APPLY` checks the image once more: an RP2350 Arm image, flagged
  "try before you buy" (`update.bin`, not `firmware.bin`), built for this board (`pico2` or `pico2w`,
  as its image mark says, [the image mark](#the-image-mark);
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

### In detail

- **Once per board**, flash `install.uf2` in BOOTSEL mode: it writes a
  partition table with two partitions for firmware, A and B (2024 KB
  each), and the firmware into A. The stored configuration, name, settings
  and Bluetooth bonds stay; they live outside both partitions. Firmware
  flashed without the table runs, but offers no `update`.
- **The image to send** is `update.bin` of the board's build
  (`.pio/build/pico2/` or `.pio/build/pico2w/`, the CI artifacts
  `osc-pico2` and `osc-pico2w`, or a release's
  `osc-<version>-<board>-update.bin`): `firmware.bin` with its IMAGE_DEF
  flagged "try before you buy". It is the only file of the build that
  carries the flag; `firmware.bin`, `firmware.uf2`, the ELF and
  `install.uf2` do not. `UPDATE APPLY` refuses (`ERR update_failed`) an image without the
  flag, one whose image mark is missing or names another board (`pico2`
  and `pico2w` are not interchangeable) or no RP2350 Arm image at all. Blocks of 128 bytes,
  images up to 2024 KB.
- The image goes into the partition the firmware does not run from.
  `UPDATE BEGIN` erases that partition's first sector; each further
  sector is erased when its first block comes (up to 0.4 s for that
  `DATA`).
- After `UPDATE APPLY` the board restarts into the new image by a flash
  update boot, and the boot ROM starts it on trial. The new firmware
  keeps itself (the boot ROM's explicit buy) when the core keeps it by
  the rule above (a host active over any link for 60 seconds after its
  `HELLO`) and sends `KEPT`. If it does not get that far (it crashes,
  hangs, cannot reach a host, or the board restarts first), the next
  start is the old firmware, which stays in its partition until the new
  one is kept. So after an update, keep a host connected for those 60
  seconds before anything restarts the board.
- While the running firmware is on trial (not kept yet, `trial=1`),
  `UPDATE BEGIN` answers `ERR busy`: the other partition holds the
  firmware to fall back on.
- Flashing by hand (`pio run -t upload`, which runs `picotool load -x`
  with `firmware.bin`, or `firmware.uf2` on the BOOTSEL drive) uses the
  unflagged image: on a board with the table the boot ROM puts it into
  the partition that would not start now and starts it by a flash update
  boot, kept at once, no trial; without the table it goes to the start of
  flash as before. `update.bin` is not for flashing by hand: the boot ROM
  starts a flagged image only by the flash update boot right after it
  was written, not after a later restart unless it was kept, and not at
  all on a board without the table.

## Arduino Due

**Only in the build `due_update`, and not yet tried on a board.** The
default build `due` has no update and is unchanged by it: linked for
`0x80000` like any Arduino build, its storage written through the ROM's
IAP in the original layout. See the
[the build `due_update` below](#the-build-due_update) and [troubleshooting](troubleshooting.md#getting-a-due-back)
for flashing it the first time and for getting a Due back with bossac.

- The SAM3X8E has two flash banks of 256 KB. The firmware runs from one
  and writes the image into the other; GPNVM bit 2 says which bank the
  chip boots, and that bank also appears at address 0, for which the
  update build is linked. So one image runs from either bank.
- `CAP update max=253952`: an image takes at most 992 pages (248 KB);
  the last 8 KB of each bank are no image's, and those of the second bank
  hold what the Due stores (name, the trial record twice, the own
  operation's configuration). An update leaves them alone.
- Blocks of 128 bytes (`chunk=128`), two to a flash page. Writing the
  other bank does not stop the firmware or its interrupts.
- `APPLY` also checks that the image looks like a Due image linked for
  address 0 (its stack pointer in RAM, its reset handler inside it). A
  plain Arduino build, linked for 0x80000, is refused with
  `ERR update_failed`, and so is an image without the image mark of
  `arduino-due` (each build of this firmware carries it, `due` too).
- Then the Due sets GPNVM2 to the new bank and resets. The new firmware
  is on trial until it is kept by the rule above: a host greets it over
  USB with a valid `HELLO` and stays connected for 60 s, then sends a
  line. Until then any start after the first one on trial boots the old
  firmware again, which is still in the other bank. While on trial,
  `UPDATE BEGIN` is refused (`ERR busy`): it would overwrite the way
  back.
- The trial record is stored twice, so a power cut while it is written
  leaves the one before or after; a start that cannot count itself boots
  the old firmware at once. Keeping turns the record into `kept` before
  both copies are erased, so no power cut brings a count back.
- The chip itself has no fallback: an image that fails before it gets to
  count its starts (it hangs or crashes at once) leaves the Due stuck in
  it. The SHA-256 and the check of the vector table make that unlikely;
  the way out is bossac through the programming port (the port's README).

### The build `due_update`

**Not yet tried on a board.** Everything below follows the SAM3X
datasheet and the Arduino core, but has to be proven on a Due first;
until then keep to the default build for a track.

```sh
pio run -e due_update                                       # build
pio run -e due_update -t upload --upload-port /dev/ttyACM0  # flash once, through the programming port
```

- **Flash it once with bossac** through the programming port. That erases
  the whole flash (what was stored, too: the host configures again) and
  writes bank 0. From then on, updates come over OSRP, through the native
  USB port.
- The build is linked for address 0, where the chip shows the bank it
  boots (GPNVM bit 2), so the same image runs from either bank. It takes
  at most 992 pages (248 KB, `CAP update max=253952`). A plain Arduino
  build (linked for `0x80000`) is refused as an update, and so is an
  image without the image mark of `arduino-due`, which both builds carry
  ([the image mark](#the-image-mark)). Only the
  board is checked, not the version: an older or the same version is
  taken too.
- An update writes the bank the Due does not run from, in blocks of 128
  bytes, checks the SHA-256, sets GPNVM2 to that bank and resets. The new
  firmware is on trial until it is kept: at the first line 60 s after the
  `HELLO` of a host still connected (`KEPT`; the rule of every port).
  `HELLO` says `trial=1` until then, `trial=0` from then on. Any start
  after its first one on trial, before it is kept, boots the old firmware
  again (RESET too). While on trial, `UPDATE BEGIN` answers `ERR busy`.
  See [keeping the new firmware](#keeping-the-new-firmware).
