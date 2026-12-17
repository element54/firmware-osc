# ESP32-S3

OSRP numbers pins by their GPIO number. Each is offered as input (with
pull-up or pull-down) or output.

**ESP32-S3:** GPIO 1, 2, 4–18, 21, 39–42 and 47. Not offered: GPIO 0 (OSRP
has no pin 0; also the BOOT button), 3, 45 and 46 (strapping pins), 19 and
20 (USB), 26–32 (flash), 33–37 (octal flash or PSRAM on many modules), 38
and 48 (the RGB LED of DevKitC-1 boards), 43 and 44 (UART0: the DevKitC-1's
USB-UART bridge is wired to them, and the ROM prints its boot messages on
43 while the chip starts). Modules with 1.8 V flash (e.g. N16R16VA) run
GPIO 47 at 1.8 V.
