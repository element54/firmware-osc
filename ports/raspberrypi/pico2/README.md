# OSC on the Raspberry Pi Pico 2 and Pico 2 W

How to flash it from a release, wire it and use it is in the user handbook ([Raspberry Pi Pico 2 and Pico 2 W](../../../docs/user/src/getting-started/pico2.md), [pins](../../../docs/user/src/boards/pico2.md)). This README is for building it.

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

The own operation's configuration, the name and the settings live in a
32 KB area of flash outside both partitions; flashing new firmware, by
update, upload or UF2 file, leaves them (and the Bluetooth bonds) alone.
Its eight 4 KB sectors: 0 the name, 1–2 the configuration, 3 the
settings, 4 the key of earlier firmware (erased at the start), 5–6 the
Bluetooth bonds (Pico 2 W), 7 free.

Flash writes stop both cores and every interrupt for a moment: input
edges meanwhile are missed, so the controller reads its inputs again
after each write. The watchdog (1 s) restarts the board if it hangs.

## Flash layout

The flash (4 MB): the partition table at 0 (8 KB), partition A from
0x002000 and B from 0x1FC000 (2024 KB each), 4 KB free, the reserved area
at 0x3F7000 (32 KB), and Arduino-Pico's EEPROM sector (unused) at the end
(`partitions.json`, `src/flash_storage.hpp`).
