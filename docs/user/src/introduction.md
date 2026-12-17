# Introduction

OSC (Open Slot Central) is open firmware for a slot-car track controller
that speaks [OSRP, the Open Slot Racing Protocol](https://github.com/element54/osrp).
This handbook takes you from an off-the-shelf board to a controller at
your track.

## What it does

- **Sensors**: it reports the sensors of an analog track with microsecond
  timestamps.
- **Outputs**: it switches the track power and other outputs.
- **Chaos buttons**: it cuts the power by itself when a chaos button is
  pressed.
- **Host connection**: a host such as
  [SlotPilot](https://github.com/element54/slotpilot) talks to it over
  USB, TCP (Wi-Fi, or Ethernet on the Waveshare board) or Bluetooth LE.
- **Own operation**: without a host it runs the track by itself with the
  configuration a host set last ([own operation](using/own-operation.md)).

## What you need

- **An off-the-shelf board**: an ESP32-C3 or ESP32-S3 board, the Waveshare
  ESP32-S3-ETH-8DI-8RO, a Raspberry Pi Pico 2 or Pico 2 W, or an Arduino
  Due ([choosing a board](getting-started/choosing-a-board.md)). Most are
  not yet tried with the current firmware ([status](reference/status.md)).
- **A USB cable and a computer** to flash a
  [release file](reference/release-files.md) onto it.
- **Sensors, buttons and relays** for the track, wired as the pin tables
  under **Boards and pins** say.
- **A host**, such as SlotPilot, for racing.

## Where to start

- **Getting started**: pick your board's page; it takes you from the box
  to a connected host.
- **Using OSC**: each topic in depth.
- [Troubleshooting](using/troubleshooting.md): when something does not
  work.
- [Glossary](reference/glossary.md): the words this handbook uses.
