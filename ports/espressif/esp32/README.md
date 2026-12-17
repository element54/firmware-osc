# OSC on the ESP32-C3 and ESP32-S3

How to flash it from a release, wire it and use it is in the user handbook ([ESP32-C3 and ESP32-S3](../../../docs/user/src/getting-started/esp32.md), pins of the [ESP32-C3](../../../docs/user/src/boards/esp32-c3.md), the [ESP32-S3](../../../docs/user/src/boards/esp32-s3.md) and the [Waveshare board](../../../docs/user/src/boards/waveshare-eth-8di-8ro.md)). This README is for building it.

## Building and flashing

Needs [ESP-IDF](https://docs.espressif.com/projects/esp-idf/) 6.1 or
newer. The mDNS component, and for the ESP32-S3 the driver of the Ethernet
chip W5500, are fetched from the ESP Component Registry on the first build
(`dependencies.lock.<target>`, one per chip, pins their versions).

```sh
. $IDF_PATH/export.sh
cd ports/espressif/esp32
idf.py set-target esp32c3     # once; esp32s3 for an ESP32-S3
idf.py build
idf.py -p /dev/ttyACM0 flash  # the chip's own USB port
```

`flash` writes the bootloader, the partition table (`partitions.csv`: two
app slots of 1984 KB on 4 MB of flash; larger flash stays unused), the
initial `otadata` and the app into `ota_0`, and leaves NVS as it is. The
first installation needs this once by cable; after that a host updates it
over OSRP
([firmware update](../../../docs/user/src/using/update.md)).

Changing the chip means a new `set-target` (it starts the build afresh).
CI builds both in Espressif's `espressif/idf` image and keeps the binaries as
an artifact, with `build/merged-binary.bin` (`idf.py merge-bin`: everything
`flash` writes in one image for offset 0, which covers NVS as well). A
release has them for every board
([release files](../../../docs/user/src/reference/release-files.md)).

USB Serial/JTAG speaks only OSRP: the firmware has no console. Its log
messages (warnings and errors, and a few of its own) go to the active
connection as plain text lines, which hosts drop as they drop the ROM's
boot messages.

## Boards

Boards with inputs and relays of their own are chosen when building
(`menuconfig`, "OSC board", or a defaults file in `boards/`).

**Waveshare ESP32-S3-ETH-8DI-8RO and ESP32-S3-POE-ETH-8DI-8RO** (the same
pins; module ESP32-S3-WROOM-1U-N16R8; `board=esp32-s3-8di-8ro`): built with

```sh
idf.py -D SDKCONFIG_DEFAULTS="sdkconfig.defaults;boards/waveshare-eth-8di-8ro.defaults" \
  set-target esp32s3 build
```

Its pins are in the handbook: [Waveshare ESP32-S3-ETH-8DI-8RO](../../../docs/user/src/boards/waveshare-eth-8di-8ro.md).
