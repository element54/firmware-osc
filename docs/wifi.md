# Wi-Fi setup

On the ESP32-C3, the ESP32-S3 and the Raspberry Pi Pico 2 W.

Without a network stored, or when it cannot join for 20 s, the controller
opens an open access point of its own, `OSC-<last four digits of the uid>`.
Join it and open http://192.168.4.1/ to enter the network's name and
password; the controller restarts and joins it, and the access point is
gone. The Pico 2 W tries the stored network again every 30 s while nobody
is on that page.

The network and its password are the OSRP settings `wifi_ssid` and
`wifi_password` (with `radios`, which radios may run), so a host with the
controller's key can change them too (`SET … proof=…`; the password over
USB or Bluetooth LE only, never over TCP). The setup page changes them at
the device itself, as a button would: it needs no key, since only who is
in range of the setup access point reaches it (the ESP32 serves the page
only while the access point is open, and only to its own stations). A password is empty (an
open network) or 8 to 63 characters. See the ports' READMEs
([ESP32](../ports/espressif/esp32/README.md),
[Pico 2](../ports/raspberrypi/pico2/README.md)).

Holding the board's button for 5 seconds forgets the network, and the
[Bluetooth bonds](bluetooth.md) with it, switches every radio back on
(the setting `radios`), clears the controller's key and restarts:

| Board | Button |
| --- | --- |
| ESP32-C3 | BOOT (GPIO 9) |
| ESP32-S3 | BOOT (GPIO 0) |
| Pico 2 W | BOOTSEL |

Once joined, it is `osrp-<uid>.local`, listens on TCP port 7350 and
announces itself by mDNS (`_osrp._tcp`) as `OSRP <name>`, or `OSRP <uid>`
while it has no name, so SlotPilot finds it by its uid.

The controller serves one host at a time, whatever the link: the host
whose `HELLO` came last, over USB, TCP or [Bluetooth LE](bluetooth.md).
Every other connection is answered `INFO` and `HELLO` only. The ESP32
keeps up to three TCP connections, the Pico 2 W two; one more closes the
oldest one whose host has not greeted it. A `HELLO` makes the outputs
safe (the track power off) until that host switches them on, and the
controller closes the TCP connection or Bluetooth LE link of the host
before; a host that resumes its own session (`HELLO 1 resume=…`, e.g.
after its TCP connection broke) keeps the track powered.

During a session the controller switches off the radios the session does
not use, so that nobody else can stop a race: over USB, Wi-Fi and
Bluetooth LE; over TCP, Bluetooth LE; over Bluetooth LE, Wi-Fi (and the
setup access point with it). They come back 30 seconds after the session
ends, so the same host can come back first. USB is never off.
