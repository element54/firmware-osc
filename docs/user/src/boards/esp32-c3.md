# ESP32-C3

This page lists the pins OSC offers on an ESP32-C3 board, and the ones
it keeps back.

OSRP numbers pins by their GPIO number. Each is offered as input (with
pull-up or pull-down) or output.

## Offered

GPIO 1, 3, 4, 5, 6, 7, 10, 20 and 21; GPIO 21 as an input only.

> **Note:** GPIO 20 and 21 are the UART pins, free because the firmware
> has no console. The ROM prints its boot messages on GPIO 21 while the
> chip starts, so an output there would switch at every start.

## Not offered

| GPIO | Why |
| --- | --- |
| 0 | OSRP has no pin 0. |
| 2 and 8 | Strapping pins; many boards have an LED on 8. |
| 9 | The BOOT button. |
| 11 | Flash supply. |
| 12–17 | Flash. |
| 18 and 19 | USB. |
