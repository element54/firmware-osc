# Development notes

These files describe how OSC is built, tested and released, and how the code works, one area each, for people working on the firmware and for Claude. They are plain Markdown, not part of the [user handbook](../user/src/SUMMARY.md). Every change to the code updates the file of its area.

## Start here

- [getting-started.md](getting-started.md): The tools, the clone with its submodule, the first host build and tests, and the simulator.
- [building.md](building.md): Building and flashing each port from source: the ESP32 with ESP-IDF, the Raspberry Pi Pico 2 and the Arduino Due with PlatformIO, their flash layouts and special builds.
- [testing.md](testing.md): The host tests against the OSRP test vectors, how they and the simulator are built, and what CI runs.
- [releasing.md](releasing.md): The version, the tag, the release workflow and its files, the changelog and the handbook online.
- [adding-a-port.md](adding-a-port.md): Adding a board to a port, or a new port.

## By area

- [layout.md](layout.md): The folders of the repository.
- [core.md](core.md): The OSC core: the OSRP submodule, `osc::Device` (connections, HELLO, commands, ticks, inputs, events, features and settings, storage) and the helpers every port shares.
- [own-operation.md](own-operation.md): Host operation, chaos inputs and the own operation without a host.
- [connections.md](connections.md): Connections per transport, the radio and Ethernet settings, `RadioPlan`, the Bluetooth LE pairing rule.
- [update.md](update.md): Firmware update over OSRP in the core, the rule that keeps a firmware on trial, the image mark.
- [port-esp32.md](port-esp32.md): The ESP-IDF firmware for the ESP32-C3, the ESP32-S3 and the Waveshare board.
- [port-pico2.md](port-pico2.md): The firmware for the Raspberry Pi Pico 2 and Pico 2 W.
- [port-arduino-due.md](port-arduino-due.md): The firmware for the Arduino Due.
