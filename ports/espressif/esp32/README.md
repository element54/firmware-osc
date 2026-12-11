# OSC on the ESP32-C3 and ESP32-S3

ESP-IDF firmware: GPIO edges stamped in the interrupt, USB Serial/JTAG,
[Wi-Fi](../../../docs/wifi.md) with a setup access point, TCP on port 7350,
mDNS, [Bluetooth LE](../../../docs/bluetooth.md), storage in NVS.

## Building and flashing

Needs [ESP-IDF](https://docs.espressif.com/projects/esp-idf/) 6.1 or
newer. The mDNS component is fetched from the ESP Component Registry on the
first build (`dependencies.lock.<target>`, one per chip, pins its version).

```sh
. $IDF_PATH/export.sh
cd ports/espressif/esp32
idf.py set-target esp32c3     # once; esp32s3 for an ESP32-S3
idf.py build
idf.py -p /dev/ttyACM0 flash  # the chip's own USB port
```

Changing the chip means a new `set-target` (it starts the build afresh).
CI builds both in Espressif's `espressif/idf` image and keeps the binaries as
an artifact.

USB Serial/JTAG speaks only OSRP: the firmware has no console. Its log
messages (warnings and errors, and a few of its own) reach the host as OSRP
log lines; the ROM's boot messages are not OSRP lines and hosts drop them.

The BOOT button (GPIO 9 on the C3, GPIO 0 on the S3): a short press lets a
Bluetooth host pair, holding it 5 seconds forgets the Wi-Fi network and the
Bluetooth bonds.

## Pins

OSRP numbers pins by their GPIO number. Each is offered as input (with
pull-up or pull-down) or output.

**ESP32-C3:** GPIO 1, 3, 4, 5, 6, 7, 10, 20 and 21. Not offered: GPIO 0
(OSRP has no pin 0), 2 and 8 (strapping pins; many boards have an LED on 8),
9 (the BOOT button), 11 (flash supply), 12–17 (flash), 18 and 19 (USB).
GPIO 20 and 21 are the UART pins, free because the firmware has no
console.

**ESP32-S3:** GPIO 1, 2, 4–18, 21, 39–42 and 47. Not offered: GPIO 0 (OSRP
has no pin 0; also the BOOT button), 3, 45 and 46 (strapping pins), 19 and
20 (USB), 26–32 (flash), 33–37 (octal flash or PSRAM on many modules), 38
and 48 (the RGB LED of DevKitC-1 boards), 43 and 44 (UART0: the DevKitC-1's
USB-UART bridge is wired to them, and the ROM prints its boot messages on
43 while the chip starts). Modules with 1.8 V flash (e.g. N16R16VA) run
GPIO 47 at 1.8 V.

## Boards

Boards with inputs and relays of their own are chosen when building
(`menuconfig`, "OSC board", or a defaults file in `boards/`).

**Waveshare ESP32-S3-ETH-8DI-8RO and ESP32-S3-POE-ETH-8DI-8RO** (the same
pins; module ESP32-S3-WROOM-1U-N16R8): built with

```sh
idf.py -D SDKCONFIG_DEFAULTS="sdkconfig.defaults;boards/waveshare-eth-8di-8ro.defaults" \
  set-target esp32s3 build
```

it offers its digital inputs DI1–DI8 as pins 4–11 (inputs only, with
pull-up; an energised input reads `L`, so wire them active low) and its
relays 1–8 as pins 49–56 (outputs only, `H` = relay on), which sit on a
TCA9554 I/O expander on I2C. A link from an input to a relay therefore
switches within a fraction of a millisecond rather than microseconds.
Every other GPIO belongs to the board (Ethernet, RS485, LED, clock,
buzzer, SD card). Ethernet is not used yet: the board joins Wi-Fi like any
other.
