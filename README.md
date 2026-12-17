# OSC: Open Slot Central

<p align="center">
  <strong>Open firmware for a slot-car track controller that speaks OSRP.</strong><br>
  Sensors with microsecond timestamps, track power and chaos buttons, over USB, TCP and Bluetooth LE.
</p>

<p align="center">
  <a href="https://github.com/element54/firmware-osc/actions/workflows/ci.yml?query=branch%3Amain"><img src="https://img.shields.io/github/actions/workflow/status/element54/firmware-osc/ci.yml?branch=main&label=CI" alt="CI status of main"></a>
  <a href="https://github.com/element54/firmware-osc/releases"><img src="https://img.shields.io/github/v/release/element54/firmware-osc?sort=semver&label=release" alt="Latest release"></a>
  <a href="LICENSE"><img src="https://img.shields.io/badge/license-MIT-blue" alt="License: MIT"></a>
  <a href="https://element54.github.io/firmware-osc/dev/"><img src="https://img.shields.io/badge/docs-handbook-blue" alt="Handbook online"></a>
</p>

OSC turns an off-the-shelf board into the controller at the track. A host
such as [SlotPilot](https://github.com/element54/slotpilot) talks to it
over [OSRP, the Open Slot Racing Protocol](https://github.com/element54/osrp).

## Highlights

- **Precise timing.** It reports the sensors of an analog track with microsecond timestamps.
- **Track power and outputs.** It switches the track power and other outputs.
- **Chaos buttons.** It cuts the power by itself when a chaos button is pressed (OSRP chaos inputs).
- **Three connections.** OSRP over USB, TCP and Bluetooth LE; SlotPilot uses the connection kind `osrp_serial`, `osrp_tcp` or `osrp_ble`.
- **No host needed.** Without a host it runs the track by itself with the configuration a host set last: track power on, and the chaos buttons switch it off and on ([own operation](docs/user/src/using/own-operation.md)).

## Boards

- **ESP32-C3 and ESP32-S3**: USB, Wi-Fi and Bluetooth LE.
- **Waveshare ESP32-S3-ETH-8DI-8RO** and its PoE version: eight inputs, eight relays, USB, Ethernet, Wi-Fi and Bluetooth LE.
- **Raspberry Pi Pico 2** (USB) and **Pico 2 W** (USB, Wi-Fi and Bluetooth LE).
- **Arduino Due**: USB.

## Documentation

- **Handbook**: [the user handbook online](https://element54.github.io/firmware-osc/dev/) (choosing a board, flashing a release, the pins, using the controller); source in `docs/user/`.
- **Developers**: the [developer docs](docs/development/README.md), with [building and flashing from source](docs/development/building.md) per port, the [tests on the host](docs/development/testing.md) and the [layout of the code](docs/development/layout.md).
- **Ports**: a README each, pointing to the above: [ESP32](ports/espressif/esp32/README.md), [Raspberry Pi Pico 2](ports/raspberrypi/pico2/README.md), [Arduino Due](ports/arduino/due/README.md).
- **OSRP**, the Open Slot Racing Protocol: [element54/osrp](https://github.com/element54/osrp).
- **SlotPilot**, race management that talks to OSC: [element54/slotpilot](https://github.com/element54/slotpilot).

## Licence

Licensed under the [MIT License](LICENSE). Firmware images also contain the
board makers' SDKs and cores, under their own licences, for example:

- ESP-IDF under Apache-2.0;
- the Arduino cores for the Due and the Pico under LGPL-2.1;
- on the Pico 2 W, BTstack and the CYW43 driver, licensed only for Raspberry Pi's boards and chips.

[THIRD-PARTY.md](THIRD-PARTY.md) lists them per board, with their licence
texts in [licenses/](licenses/).
