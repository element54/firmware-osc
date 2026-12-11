# Wi-Fi setup

On the ESP32-C3, the ESP32-S3 and the Raspberry Pi Pico 2 W.

Without a network stored, or when it cannot join for 20 s, the controller
opens an open access point of its own, `OSC-<last four digits of the uid>`.
Join it and open http://192.168.4.1/ to enter the network's name and
password; the controller restarts and joins it, and the access point is
gone. The Pico 2 W tries the stored network again every 30 s while nobody
is on that page.

Holding the board's button for 5 seconds forgets the network, and the
[Bluetooth bonds](bluetooth.md) with it, and restarts:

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
Every other connection is answered `INFO` only. A `HELLO` makes the
outputs safe (the track power off) until that host switches them on, and
the controller closes the TCP connection or Bluetooth LE link of the host
before; a host that resumes its own session (`HELLO 1 resume=…`, e.g.
after its TCP connection broke) keeps the track powered.
