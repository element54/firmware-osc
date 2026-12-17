# Changelog

All notable changes to OSC are documented in this file.

The format is based on [Keep a Changelog](https://keepachangelog.com/en/1.1.0/),
and this project adheres to [Semantic Versioning](https://semver.org/spec/v2.0.0.html).
It is generated from the commit messages with [git-cliff](https://git-cliff.org) (`git-cliff -o CHANGELOG.md`).

## [Unreleased]

First release. OSC is open firmware for a slot-car track controller that speaks OSRP, the Open Slot Racing Protocol: it reports the sensors of an analog track with microsecond timestamps, switches the track power and other outputs, and cuts the power by itself when a chaos button is pressed.

### Boards

- ESP32-C3, ESP32-S3, the Waveshare ESP32-S3-ETH-8DI-8RO and its PoE version, the Raspberry Pi Pico 2 and Pico 2 W, and the Arduino Due.

### Features

- OSRP over USB, TCP (Wi-Fi, or Ethernet on the Waveshare board) and Bluetooth LE, as far as each board has them.
- Own operation without a host, firmware update over OSRP with a way back to the firmware before, and a simulator for trying a host without a board.

How far each board is tested is in the [handbook](https://element54.github.io/firmware-osc/), which describes it all.

[unreleased]: https://github.com/element54/firmware-osc/commits/main

