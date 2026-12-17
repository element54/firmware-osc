# Release files

Each [release](https://github.com/element54/firmware-osc/releases) has the
firmware of every board, built by CI from the release's tag. The files
are named `osc-<version>-<board>…`, with the board as the controller
reports it (`board=` in `HELLO`).

| Board | First installation, by cable | Update over OSRP (the file a host sends) |
| --- | --- | --- |
| ESP32-C3, ESP32-S3, Waveshare ESP32-S3-ETH-8DI-8RO (`esp32c3`, `esp32s3`, `esp32-s3-8di-8ro`) | `…-full.bin` or `…-parts.zip` ([below](#esp32-full-image-or-parts)) | `…-update.bin` |
| Arduino Due (`arduino-due`) | `…-arduino-due.bin` with bossac, or `…-arduino-due-update.bin`, the build with update ([Arduino Due](../getting-started/arduino-due.md)) | `…-arduino-due-update.bin` |
| Raspberry Pi Pico 2 and Pico 2 W (`pico2`, `pico2w`) | `…-install.uf2` once per board, to the BOOTSEL drive; later `osc-<version>-<board>.uf2` by hand | `…-update.bin` |

## ESP32: full image or parts

| File | Flashed with | Settings, name, Bluetooth bonds |
| --- | --- | --- |
| `…-full.bin` | the whole image at offset 0 (`esptool write-flash 0x0 …`) | cleared |
| `…-parts.zip` | unpacked, `esptool --chip esp32c3 write-flash @flash_args` | kept |

## Checksums and licences

- `SHA256SUMS` has the checksums of every file.
- `THIRD-PARTY.md` and `…-licenses.zip` have the licences of the code of
  others in the images ([licences](licences.md)).
