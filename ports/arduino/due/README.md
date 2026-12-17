# OSC on the Arduino Due

How to flash it from a release, wire it and use it is in the user handbook ([Arduino Due](../../../docs/user/src/getting-started/arduino-due.md), [pins](../../../docs/user/src/boards/arduino-due.md)). This README is for building it.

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
[the handbook](../../../docs/user/src/using/update.md#the-build-due_update)). A release has both images
(`.pio/build/<env>/firmware.bin`) as `osc-<version>-arduino-due.bin` and
`osc-<version>-arduino-due-update.bin`, for bossac through the programming
port, as `pio run -t upload` uses it.

## The build `due_update`

Firmware update over OSRP, not yet tried on a board ([the handbook](../../../docs/user/src/using/update.md#the-build-due_update)):

```sh
pio run -e due_update                                       # build
pio run -e due_update -t upload --upload-port /dev/ttyACM0  # flash once, through the programming port
```

## Flash layout

The SAM3X8E has 512 KB of flash in two banks of 256 KB (1024 pages of
256 bytes each): bank 0 at `0x80000`, bank 1 at `0xC0000`. The last 32
pages of bank 1 (`0xFE000`–`0xFFFFF`, 8 KB) hold what the Due stores:
`name` 1 page and `own` (the own operation's configuration) 31 in the
default build; `name` 1, `key` 1 (earlier firmware's, erased at the
start), `boot` and `boot2` 1 each (the trial after an update, kept
twice) and `own` 28 in the build `due_update`. No image ever reaches
them.
