# ESP32-S3

This page lists the pins OSC offers on an ESP32-S3 board, and the ones
it keeps back. The Waveshare board has
[a page of its own](waveshare-eth-8di-8ro.md).

OSRP numbers pins by their GPIO number. Each is offered as input (with
pull-up or pull-down) or output.

## Offered

GPIO 1, 2, 4–18, 21, 39–42 and 47.

> **Note:** Modules with 1.8 V flash (e.g. N16R16VA) run GPIO 47 at
> 1.8 V.

## Not offered

| GPIO | Why |
| --- | --- |
| 0 | OSRP has no pin 0; also the BOOT button. |
| 3, 45 and 46 | Strapping pins. |
| 19 and 20 | USB. |
| 26–32 | Flash. |
| 33–37 | Octal flash or PSRAM on many modules. |
| 38 and 48 | The RGB LED of DevKitC-1 boards. |
| 43 and 44 | UART0: the DevKitC-1's USB-UART bridge is wired to them, and the ROM prints its boot messages on 43 while the chip starts. |
