# Building and flashing from source

How to build each port's firmware from the source and flash it, for developers. Flashing the files of a release is in the user handbook ([release files](../user/src/reference/release-files.md), and the getting-started page of each board).

Before building a port, the host build and tests in [getting-started.md](getting-started.md) are the quicker check of a change to the core; [testing.md](testing.md) has what CI builds.

- [ESP32-C3 and ESP32-S3](#esp32-c3-and-esp32-s3), with the Waveshare ESP32-S3-ETH-8DI-8RO: ESP-IDF.
- [Raspberry Pi Pico 2 and Pico 2 W](#raspberry-pi-pico-2-and-pico-2-w): PlatformIO with the Arduino-Pico core.
- [Arduino Due](#arduino-due): PlatformIO with the Arduino core.

How each port works inside is in [port-esp32.md](port-esp32.md), [port-pico2.md](port-pico2.md) and [port-arduino-due.md](port-arduino-due.md).

## ESP32-C3 and ESP32-S3

### Building and flashing

Needs [ESP-IDF](https://docs.espressif.com/projects/esp-idf/) 6.1 or newer. The mDNS component, and for the ESP32-S3 the driver of the Ethernet chip W5500, are fetched from the ESP Component Registry on the first build (`dependencies.lock.<target>`, one per chip, pins their versions).

```sh
. $IDF_PATH/export.sh
cd ports/espressif/esp32
idf.py set-target esp32c3     # once; esp32s3 for an ESP32-S3
idf.py build
idf.py -p /dev/ttyACM0 flash  # the chip's own USB port
```

- **What `flash` writes:** the bootloader, the partition table (`partitions.csv`: two app slots of 1984 KB on 4 MB of flash; larger flash stays unused), the initial `otadata` and the app into `ota_0`. It leaves NVS as it is.
- **By cable once:** the first installation needs this once; after that a host updates it over OSRP ([firmware update](../user/src/using/update.md)).
- **Another chip** means a new `set-target` (it starts the build afresh).
- **CI** builds both in Espressif's `espressif/idf` image and keeps the binaries as an artifact, with `build/merged-binary.bin` (`idf.py merge-bin`: everything `flash` writes in one image for offset 0, which covers NVS as well). A release has them for every board ([release files](../user/src/reference/release-files.md)).

### Console

USB Serial/JTAG speaks only OSRP: the firmware has no console. Its log messages (warnings and errors, and a few of its own) go to the active connection as plain text lines, which hosts drop as they drop the ROM's boot messages.

### Boards

Boards with inputs and relays of their own are chosen when building (`menuconfig`, "OSC board", or a defaults file in `boards/`).

**Waveshare ESP32-S3-ETH-8DI-8RO and ESP32-S3-POE-ETH-8DI-8RO** (the same pins; module ESP32-S3-WROOM-1U-N16R8; `board=esp32-s3-8di-8ro`), built with:

```sh
idf.py -D SDKCONFIG_DEFAULTS="sdkconfig.defaults;boards/waveshare-eth-8di-8ro.defaults" \
  set-target esp32s3 build
```

Its pins are in the handbook: [Waveshare ESP32-S3-ETH-8DI-8RO](../user/src/boards/waveshare-eth-8di-8ro.md).

## Raspberry Pi Pico 2 and Pico 2 W

### Building and flashing

Needs [PlatformIO](https://platformio.org/). `platformio.ini` pins Max Gerhardt's `raspberrypi` platform, which carries the [Arduino-Pico](https://github.com/earlephilhower/arduino-pico) core, and the core's release 6.0.0; PlatformIO fetches both, and the toolchain, on the first build.

Two environments: `pico2` (USB only) and `pico2w` (USB, Wi-Fi and Bluetooth LE).

```sh
cd ports/raspberrypi/pico2
pio run                      # build both
pio run -e pico2w -t upload  # flash a Pico 2 W over USB (pico2 for a Pico 2)
```

### Build files

Each build makes these files in `.pio/build/<env>/` (`pico2` or `pico2w`). CI keeps them as artifacts, and a release has them as `osc-<version>-<board>-install.uf2`, `…-update.bin` and `osc-<version>-<board>.uf2`.

| File | What for |
| --- | --- |
| `install.uf2` | Once per board: the partition table and the firmware. |
| `update.bin` | The update image a host sends over OSRP (`UPDATE`): `firmware.bin` flagged "try before you buy", the only file with the flag. Not for flashing by hand. |
| `firmware.uf2`, `firmware.bin` | The firmware to flash by hand (BOOTSEL drive, `pio run -t upload`), with or without the table; not flagged. |

A board without the A/B partition table gets `.pio/build/<env>/install.uf2` once (BOOTSEL drive); `update.bin` is the image a host sends with `UPDATE` (`firmware.bin`/`firmware.uf2` are for flashing by hand).

### Storage and flash writes

- The own operation's configuration, the name and the settings live in a 32 KB area of flash outside both partitions. Flashing new firmware, by update, upload or UF2 file, leaves them (and the Bluetooth bonds) alone.
- Its eight 4 KB sectors: 0 the name, 1–2 the configuration, 3 the settings, 4 the key of earlier firmware (erased at the start), 5–6 the Bluetooth bonds (Pico 2 W), 7 free.
- Flash writes stop both cores and every interrupt for a moment: input edges meanwhile are missed, so the controller reads its inputs again after each write.
- The watchdog (1 s) restarts the board if it hangs.

### Flash layout of the Pico 2

The flash (4 MB), from `partitions.json` and `src/flash_storage.hpp`:

| Offset | Size | What |
| --- | --- | --- |
| 0 | 8 KB | the partition table |
| 0x002000 | 2024 KB | partition A |
| 0x1FC000 | 2024 KB | partition B |
| | 4 KB | free |
| 0x3F7000 | 32 KB | the reserved area |
| the end | | Arduino-Pico's EEPROM sector (unused) |

## Arduino Due

### Building and flashing

Needs [PlatformIO](https://platformio.org/) (it fetches the toolchain and the Arduino core on the first build):

```sh
cd ports/arduino/due
pio run                                       # build
pio run -t upload --upload-port /dev/ttyACM0  # flash
```

- **The default build, `due`,** is unchanged by the update work: linked for `0x80000`, storage written through the ROM's IAP in the original layout.
- **A second build, `due_update`,** adds firmware update over OSRP; it is not yet tried on a board (see [the handbook](../user/src/using/update.md#the-build-due_update)).
- **A release** has both images (`.pio/build/<env>/firmware.bin`) as `osc-<version>-arduino-due.bin` and `osc-<version>-arduino-due-update.bin`, for bossac through the programming port, as `pio run -t upload` uses it.

### The build `due_update`

Firmware update over OSRP, not yet tried on a board ([the handbook](../user/src/using/update.md#the-build-due_update)):

```sh
pio run -e due_update                                       # build
pio run -e due_update -t upload --upload-port /dev/ttyACM0  # flash once, through the programming port
```

### Flash layout of the Due

The SAM3X8E has 512 KB of flash in two banks of 256 KB (1024 pages of 256 bytes each): bank 0 at `0x80000`, bank 1 at `0xC0000`.

The last 32 pages of bank 1 (`0xFE000`–`0xFFFFF`, 8 KB) hold what the Due stores; no image ever reaches them:

| Build | Pages |
| --- | --- |
| default | `name` 1 page and `own` (the own operation's configuration) 31 |
| `due_update` | `name` 1, `key` 1 (earlier firmware's, erased at the start), `boot` and `boot2` 1 each (the trial after an update, kept twice) and `own` 28 |
