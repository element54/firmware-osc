# OSC: Open Slot Central

Open firmware for a slot-car track controller that speaks
[OSRP, the Open Slot Racing Protocol](https://github.com/element54/osrp). It reports the sensors of
an analog track with microsecond timestamps, switches the track power and
other outputs, and cuts the power by itself when a chaos button is pressed
(OSRP chaos inputs). It speaks OSRP over USB, TCP and Bluetooth LE.
SlotPilot talks to it as the connection kind `osrp_serial`, `osrp_tcp` or
`osrp_ble`.
Without a host it runs the track by itself with the configuration a host
set last: track power on, and the chaos buttons switch it off and on
([own operation](docs/user/src/using/own-operation.md)).

## Boards

- ESP32-C3 and ESP32-S3: USB, Wi-Fi and Bluetooth LE.
- Waveshare ESP32-S3-ETH-8DI-8RO and its PoE version: eight inputs, eight relays, USB, Ethernet, Wi-Fi and Bluetooth LE.
- Raspberry Pi Pico 2 (USB) and Pico 2 W (USB, Wi-Fi and Bluetooth LE).
- Arduino Due: USB.

## Documentation

- The [user handbook](https://element54.github.io/firmware-osc/dev/): choosing a board, flashing a release, the pins, and using the controller. Its source is in `docs/user/`.
- Building the firmware: [building and flashing from source](docs/development/building.md), per port; the [tests on the host](docs/development/testing.md) and the [layout of the code](docs/development/layout.md); the README of each port ([ESP32](ports/espressif/esp32/README.md), [Raspberry Pi Pico 2](ports/raspberrypi/pico2/README.md), [Arduino Due](ports/arduino/due/README.md)) points there.

## Licence

Licensed under the [MIT License](LICENSE). Firmware images also contain the
board makers' SDKs and cores, under their own licences (e.g. ESP-IDF under
Apache-2.0, the Arduino cores for the Due and the Pico under LGPL-2.1, and on
the Pico 2 W BTstack and the CYW43 driver, licensed only for Raspberry Pi's
boards and chips): [THIRD-PARTY.md](THIRD-PARTY.md) lists them per board,
with their licence texts in [licenses/](licenses/).
