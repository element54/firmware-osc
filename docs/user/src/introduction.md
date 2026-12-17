# Introduction

OSC (Open Slot Central) is open firmware for a slot-car track controller
that speaks [OSRP, the Open Slot Racing Protocol](https://github.com/element54/osrp).
It reports the sensors of an analog track with microsecond timestamps,
switches the track power and other outputs, and cuts the power by itself
when a chaos button is pressed. A host such as
[SlotPilot](https://github.com/element54/slotpilot) talks to it over USB,
TCP (Wi-Fi, or Ethernet on the Waveshare board) or Bluetooth LE. Without
a host it runs the track by itself with the configuration a host set
last ([own operation](using/own-operation.md)).

## What you need

- An off-the-shelf board: an ESP32-C3 or ESP32-S3 board, the Waveshare
  ESP32-S3-ETH-8DI-8RO, a Raspberry Pi Pico 2 or Pico 2 W, or an Arduino
  Due ([choosing a board](getting-started/choosing-a-board.md)). Most
  are not yet tried with the current firmware
  ([status](reference/status.md)).
- A USB cable and a computer to flash a [release
  file](reference/release-files.md) onto it.
- Sensors, buttons and relays for the track, wired as the pin tables
  under **Boards and pins** say.
- A host, such as SlotPilot, for racing.

## Where to start

Pick your board's page under **Getting started**: it takes you from
the box to a connected host. The pages under **Using OSC** explain each
topic in depth, and [troubleshooting](using/troubleshooting.md) helps
when something does not work.
