# Firmware update over OSRP

A host such as SlotPilot updates a controller's firmware over the OSRP
link it already has (OSRP section 8, capability `update`): USB, TCP or
Bluetooth LE, whichever the board offers. With the controller's key it
proves `UPDATE BEGIN`, sends the image in blocks, `UPDATE END` checks it
and `UPDATE APPLY` starts it. The controller writes the new image beside
the firmware it runs and switches only after checking it; if the new
firmware does not start, the old one starts again. A board offers it when
its port lists the capability `update` in `CAP` (with `max`, the largest
image it takes). Each port says below what it writes where and what
happens when a new firmware does not start.

## The key

`UPDATE BEGIN` needs a proof (OSRP section 7.1): an HMAC over a fresh
nonce with a key of 32 bytes that the controller and the host share; the
host keeps it per device `uid`. The host sets the key once **over USB**
(`KEY set <64 hex digits>`, OSRP section 7.2); TCP and Bluetooth LE refuse
it. Without a key, a controller answers every update `ERR auth_required`.
A forgotten key is cleared at the controller itself (the port's README
says how), never over OSRP; clearing it leaves the firmware as it is.

## What the host sends

1. Check the image is for the board: `HELLO` and `INFO` say `board=`,
   the image says its board too (below, "The image mark"). Each port
   names the file to send.
2. Prove and send it:

   ```
   AUTH hmac                                         → OK nonce=…
   UPDATE BEGIN size=<bytes> sha256=<hex> version=<v> proof=…
                                                     → OK chunk=<bytes>
   UPDATE DATA <offset> <Base64 of chunk bytes>      → OK   (every block)
   UPDATE END                                        → OK   (every byte there, SHA-256 right)
   UPDATE APPLY                                      → OK   (then the restart)
   ```

   Blocks may come in any order; up to 8 may be sent before waiting for
   their answers.
3. `END` compares the image's SHA-256 with the one the proof covers, and
   `APPLY` checks it once more as written; both read the whole image back
   and take a few seconds on a large one. After `APPLY` the controller
   enters the safe state, lets go of its outputs and restarts into the new
   firmware, which reports its new `fw` and `boot`, and `trial=1`, in
   `HELLO`.
4. Open a session with it at once (a valid `HELLO`) and hold it with a
   line every second (e.g. `PING`; `INFO` does not count), asking `INFO`
   until it reports `trial=0`: the controller has kept the new firmware
   (after 30 seconds of such a session, or a `BYE` after at least 10
   seconds; a `BYE` sooner only starts the count afresh).

## The image mark

Every image of the Pico 2, the Pico 2 W and the Arduino Due (all
builds) carries a mark of 48 bytes, once, at an offset that is a
multiple of 4, so that a host can check the board and show the version
before it sends an image:

| Bytes | Field | Holds |
| --- | --- | --- |
| 0–15 | magic | `7F` `OSC image mark` `02` (16 bytes) |
| 16–31 | board | the board as `HELLO` and `INFO` send it in `board=`, zero-padded |
| 32–47 | version | the firmware version as `HELLO` and `INFO` send it in `fw=`, zero-padded |

A text of 16 bytes has no terminating zero. The magic occurs nowhere
else in an image: a host searches for it, takes an image only with
exactly one mark, and compares the board with the device's `board=`.
The device checks it again at `UPDATE APPLY`: an image without the mark,
with the magic twice or for another board is refused (`ERR
update_failed`). Boards are `pico2`, `pico2w` and `arduino-due`.

The ESP32 images have their own mark instead (below): the version in
ESP-IDF's app description, the board right after it.

## Keeping the new firmware

A new firmware starts on trial. Every port keeps it by the same rule:
once a host has opened a session with it by a valid `HELLO` and held it
for 30 seconds without a break (on its connection, a line that counts
at least every 2 seconds; `INFO` and a `HELLO` not answered `OK` never
count, and a session left without its host, which lasts until it expires
60 seconds after the host's last line that counts, does not either) and
without a watchdog strike, or has ended such a session cleanly with
`BYE` after holding it at least 10 seconds. Every port asks the core's
`osc::KeepRule`. Not at `HELLO` already, so that a firmware that fails shortly
after (a crash, a hang, a link that breaks) still falls back. Until it is
kept, `HELLO` and `INFO` report `trial=1` (OSRP section 8), any restart
starts the old firmware again, and `UPDATE BEGIN` answers `ERR busy`: the
place the new image would go holds the firmware to fall back on. From the
moment the port keeps it they report `trial=0`, so a host asks `INFO`
while it holds the session, rather than waiting a fixed time. The rule
keeps a firmware well within what section 8 promises: at the latest 60 s
into a session with a line that counts every second and no watchdog
strike.

Never update a controller while a race runs: it cannot know.

## ESP32-C3 and ESP32-S3

The [ESP32 port](../ports/espressif/esp32/README.md) uses ESP-IDF's two
app slots and its bootloader's rollback. The image is `build/osc.bin` of
an ESP-IDF build of this firmware for the same chip and board.

**Two app slots.** The flash holds two app slots (`ota_0`, `ota_1`, 1984 KB
each, `partitions.csv`) and `otadata`, which says which one starts. An
update goes to the slot the firmware does not run from, in blocks of 160
bytes; each 4 KB flash sector is erased when the first block reaches it.
`APPLY` refuses (`update_failed`, the old firmware stays) an image for
another chip, an image that is no OSC firmware and one for another board
(each image carries its board name, e.g. `esp32c3` or
`waveshare-esp32-s3-eth-8di-8ro`), then ESP-IDF checks the image itself
(segments, checksum, SHA-256, chip revision). The ESP32's mark is not
the image mark of the other ports: ESP-IDF's app description
(`esp_app_desc_t`, with the version) is followed in `.rodata_custom_desc`
by the magic `OSCB` (4 bytes) and the board name (44 bytes, zero-padded),
at the fixed offset 288 of the image (image header, first segment's
header, app description).

**Rollback.** A new firmware starts on trial and keeps itself by the rule
above (`osc::KeepRule`: a session over USB, TCP or Bluetooth LE held 30
seconds after a valid `HELLO`, or a `BYE` after at least 10), marking itself valid for
ESP-IDF's bootloader. Until then every reset (power off and on, a crash, the
button, the setup page) starts the old firmware again, and `UPDATE BEGIN`
is refused (`ERR busy`: the other slot holds the old firmware). So a
firmware that no host can talk to, or that fails soon after, is gone after
one power cycle. The next host after a rollback gets a log line naming the
firmware that was not kept, once. Settings, key, bonds,
configuration and name live in NVS, not in the slots: the old firmware
finds them as the new one left them.

**Once by cable.** Firmware from before updates (no `update` in `CAP`)
has a single app partition. The first firmware with
updates has to be flashed once by cable, with its bootloader, partition
table and `otadata`, as `idf.py flash` does:

```sh
idf.py -p /dev/ttyACM0 flash
```

or, in the folder of the files of a CI build (`flash_args`, `osc.bin`,
`ota_data_initial.bin`, `bootloader/`, `partition_table/`):

```sh
python -m esptool --chip esp32c3 write-flash @flash_args   # or esp32s3
```

Do not erase the flash (`erase-flash`): the NVS partition keeps its offset
and size, so the settings, the key and the Bluetooth bonds stay. A build
folder from before updates keeps its old `sdkconfig` (single app, no
rollback); the build then stops with an error: delete `sdkconfig` (`idf.py fullclean` keeps it) and build again. The app
starts in `ota_0`, where the old one was. A controller whose partition
table was not flashed has no second slot and offers no `update`.

**The key** is cleared by holding the BOOT button 5 seconds, which also
sets the radio settings back, forgets the Bluetooth bonds and restarts;
the firmware stays.

## Raspberry Pi Pico 2 and Pico 2 W

The [Pico port](../ports/raspberrypi/pico2/README.md) uses the RP2350's
partitions and its boot ROM's "try before you buy":

- **Once per board**, flash `install.uf2` in BOOTSEL mode: it writes a
  partition table with two partitions for firmware, A and B (2024 KB
  each), and the firmware into A. The stored configuration, name, key and
  Bluetooth bonds stay; they live outside both partitions. Firmware
  flashed without the table runs, but offers no `update`.
- **The image to send** is `update.bin` of the board's build
  (`.pio/build/pico2/` or `.pio/build/pico2w/`, or the CI artifacts
  `osc-pico2` and `osc-pico2w`): `firmware.bin` with its IMAGE_DEF
  flagged "try before you buy". It is the only file of the build that
  carries the flag; `firmware.bin`, `firmware.uf2`, the ELF and
  `install.uf2` do not. `UPDATE APPLY` refuses (`ERR update_failed`) an image without the
  flag, one whose image mark is missing or names another board (`pico2`
  and `pico2w` are not interchangeable) or no RP2350 Arm image at all. Blocks of 128 bytes,
  images up to 2024 KB. Firmware from before the image mark with
  version (whose mark ends in `01`) refuses every `update.bin` of today
  for want of its old mark: flash such a board once over USB or BOOTSEL
  (below, flashing by hand).
- The image goes into the partition the firmware does not run from.
  `UPDATE BEGIN` erases that partition's first sector; each further
  sector is erased when its first block comes (up to 0.4 s for that
  `DATA`).
- After `UPDATE APPLY` the board restarts into the new image by a flash
  update boot, and the boot ROM starts it on trial. The new firmware
  keeps itself (the boot ROM's explicit buy) once the core's
  `osc::KeepRule` says so: a host has held a
  session with it (a valid `HELLO` over any link) for 30 seconds without
  a break (a line at least every 2 seconds) and without a watchdog
  strike, or has ended it cleanly with `BYE` after at least 10 seconds,
  and logs `L info "new
  firmware kept"` if a session is still open. If it does not get that
  far (it crashes, hangs, cannot reach a host, or the board restarts
  first), the next start is the old firmware, which stays in its
  partition until the new one is kept. So after an update, hold a
  session for 30 seconds (or end it with `BYE` after 10) before anything restarts
  the board.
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
- The key: set over USB; holding BOOTSEL 5 seconds clears it (on the
  Pico 2 W also the Wi-Fi network and the Bluetooth bonds, then it
  restarts). The firmware stays.

## Arduino Due

**Only in the build `due_update`, and not yet tried on a board.** The
default build `due` has no update and is unchanged by it: linked for
`0x80000` like any Arduino build, its storage written through the ROM's
IAP in the original layout. See the
[port's README](../ports/arduino/due/README.md#firmware-update-build-due_update)
for flashing it the first time and for getting a Due back with bossac.

- The SAM3X8E has two flash banks of 256 KB. The firmware runs from one
  and writes the image into the other; GPNVM bit 2 says which bank the
  chip boots, and that bank also appears at address 0, for which the
  update build is linked. So one image runs from either bank.
- `CAP update max=253952`: an image takes at most 992 pages (248 KB);
  the last 8 KB of each bank are no image's, and those of the second bank
  hold what the Due stores (`persist`: name, key, the trial record twice,
  configuration). An update leaves them alone.
- Blocks of 128 bytes (`chunk=128`), two to a flash page; they may come
  in any order and again. Writing the other bank does not stop the
  firmware or its interrupts.
- `APPLY` also checks that the image looks like a Due image linked for
  address 0 (its stack pointer in RAM, its reset handler inside it). A
  plain Arduino build, linked for 0x80000, is refused with
  `ERR update_failed`, and so is an image without the image mark of
  `arduino-due` (each build of this firmware carries it, `due` too).
- Then the Due sets GPNVM2 to the new bank and resets. The new firmware
  is on trial until it is kept by the rule above (`osc::KeepRule`): a
  host opens a session over USB with a valid `HELLO` and holds it for
  30 s (a line at least every 2 s, not `INFO`) without the watchdog striking,
  or ends it with `BYE` after holding it at least 10 s. A gap, a strike
  or a `BYE` sooner starts the count afresh. Until then any start after
  the first one on trial boots the old firmware again, which is still in
  the other bank. While on trial, `UPDATE BEGIN` is refused
  (`ERR busy`): it would overwrite the way back. So after an update,
  send `HELLO` first and keep the session for 30 s (or end it with `BYE`
  after 10 s) before the next update.
- The trial record is stored twice, so a power cut while it is written
  leaves the one before or after; a start that cannot count itself boots
  the old firmware at once. Keeping turns the record into `kept` before
  both copies are erased, so no power cut brings a count back.
- The chip itself has no fallback: an image that fails before it gets to
  count its starts (it hangs or crashes at once) leaves the Due stuck in
  it. The SHA-256 and the check of the vector table make that unlikely;
  the way out is bossac through the programming port (the port's README).
- The key: set over the native USB port; pressing RESET twice, the second
  time within 3 s of the first start, clears it. On trial, the first press
  already falls back to the old firmware.
