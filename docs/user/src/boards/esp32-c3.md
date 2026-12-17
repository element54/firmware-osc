# ESP32-C3

OSRP numbers pins by their GPIO number. Each is offered as input (with
pull-up or pull-down) or output.

**ESP32-C3:** GPIO 1, 3, 4, 5, 6, 7, 10, 20 and 21, GPIO 21 as an input
only. Not offered: GPIO 0 (OSRP has no pin 0), 2 and 8 (strapping pins;
many boards have an LED on 8), 9 (the BOOT button), 11 (flash supply),
12–17 (flash), 18 and 19 (USB). GPIO 20 and 21 are the UART pins, free
because the firmware has no console; the ROM prints its boot messages on
GPIO 21 while the chip starts, so an output there would switch at every
start.
