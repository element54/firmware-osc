# How far each board is tested

What is done, what is tested on the host and what has been tried on a
board. Only the ESP32-S3 has run on a board so far, on the Waveshare
ESP32-S3-ETH-8DI-8RO, and that with the protocol before its
simplification; everything else builds but is not yet tried on a board.

| Part | State |
| --- | --- |
| [OSC core](#osc-core) | done, tested on the host |
| [Simulator on the host](#simulator-on-the-host) | done |
| [ESP-IDF firmware](#esp-idf-firmware-esp32-c3-and-esp32-s3) | ESP32-S3: tested on a board (older protocol); ESP32-C3: builds |
| [Ethernet](#ethernet) | rules tested on the host; builds |
| [Arduino Due firmware](#arduino-due-firmware) | builds |
| [Pico 2 and Pico 2 W firmware](#raspberry-pi-pico-2-and-pico-2-w-firmware) | builds |
| [Bluetooth LE](#bluetooth-le) | ESP32-S3: tested on a board (older protocol); ESP32-C3 and Pico 2 W: builds |
| [Settings and radios](#settings-and-radios) | ESP32-S3: tested on a board (older protocol); Pico 2 W: builds |
| [Own operation](#own-operation-without-a-host) | tested on the host |
| [Firmware update](#firmware-update) | ESP32-S3: tested on a board (older protocol); the others: builds |

## OSC core

`lib/osc-core`: OSRP 1.0 as of the specification's commit in `osrp/`
(every session vector for devices passes):

- lines with checksums;
- one active connection (the newest valid `HELLO` takes over);
- configuration with chaos inputs, debouncing;
- events with acknowledgement and resending;
- outputs, long commands with `WAIT`, name, settings;
- the protocol of firmware update with its trial;
- the own operation without a host.

**State:** done, tested on the host.

## Simulator on the host

`osc_sim`, OSRP over TCP and a serial link on stdin ([simulator
osc_sim](simulator.md)).

**State:** done.

## ESP-IDF firmware (ESP32-C3 and ESP32-S3)

`ports/espressif/esp32/main`: GPIO edges stamped in the interrupt, USB
Serial/JTAG, Wi-Fi with a setup access point, TCP on port 7350, mDNS,
storage in NVS.

**State:**

- **ESP32-S3:** tested on the Waveshare ESP32-S3-ETH-8DI-8RO with
  SlotPilot and the protocol before its simplification (USB, Wi-Fi with
  the setup access point, mDNS, TCP, inputs and relays, a short race).
- **ESP32-C3:** builds, not yet tried on a board.

## Ethernet

Waveshare ESP32-S3-ETH-8DI-8RO and its PoE version: DHCP, link-local or
a fixed address, Wi-Fi off while the cable has one
([Ethernet](../using/ethernet.md)).

**State:** rules tested on the host; builds, not yet tried on a board.

## Arduino Due firmware

`ports/arduino/due/`, PlatformIO: pin edges stamped in the interrupt,
the native USB port, storage in flash.

**State:** builds; not yet tried on a board.

## Raspberry Pi Pico 2 and Pico 2 W firmware

`ports/raspberrypi/pico2/`, PlatformIO with the Arduino-Pico core: pin
edges stamped in the interrupt, USB, storage in flash; on the Pico 2 W
also Wi-Fi with a setup access point, TCP on port 7350, mDNS.

**State:** builds; not yet tried on a board.

## Bluetooth LE

ESP32-C3, ESP32-S3, Pico 2 W: the OSRP service with its scan response,
pairing with bonding, two links, beside Wi-Fi ([Bluetooth
LE](../using/bluetooth.md)).

**State:**

- **ESP32-S3:** tested on the Waveshare ESP32-S3-ETH-8DI-8RO with the
  protocol before its simplification (pairing, a connection).
- **ESP32-C3 and Pico 2 W:** builds, not yet tried on a board.

## Settings and radios

Settings (`radios`, Wi-Fi network and password), switching radios off
while a connection is active, more than one TCP connection and Bluetooth
LE link: in the core, used by the ESP32 and the Pico 2 W. The Due and
the Pico 2 have no radio, so no settings.

**State:**

- **ESP32-S3:** tested on the Waveshare ESP32-S3-ETH-8DI-8RO with the
  protocol before its simplification (Wi-Fi settings, radios off during
  a session over USB and TCP, the BOOT button's reset).
- **Pico 2 W:** builds, not yet tried on a board.

## Own operation without a host

[Own operation](../using/own-operation.md): in the core, used by every
port.

**State:** tested on the host; not yet tried on a board.

## Firmware update

[Firmware update](../using/update.md): protocol in the core, over USB
only.

| Board | How |
| --- | --- |
| ESP32-C3 and ESP32-S3 | with rollback |
| Raspberry Pi Pico 2 and Pico 2 W | A/B partitions with "try before you buy" |
| Arduino Due | in its build `due_update`, through the second flash bank (the default build `due` unchanged) |

A new firmware is kept at the first line 60 s after the `HELLO` of a
host still active (`KEPT`), reports `trial=1` in `HELLO` and refuses
`UPDATE BEGIN` (`ERR busy`) until then.

**State:**

- **ESP32-S3:** tested on the Waveshare ESP32-S3-ETH-8DI-8RO with the
  protocol before its simplification (update with its trial, and back to
  the old firmware after power was cut before).
- **The others:** builds, not yet tried on a board.
