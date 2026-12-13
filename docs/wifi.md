# Wi-Fi setup

On the ESP32-C3, the ESP32-S3 and the Raspberry Pi Pico 2 W.

Without a network stored, or when it cannot join for 20 s, the controller
opens an open access point of its own, `OSC-<last four digits of the uid>`.
Join it and open http://192.168.4.1/ to enter the network's name and
password; the controller restarts and joins it, and the access point is
gone. On a board with [Ethernet](../ports/espressif/esp32/README.md#ethernet),
Wi-Fi and the access point are off while the controller has an address over
the cable: to set Wi-Fi up at its page, pull the cable. The Pico 2 W tries the stored network again every 30 s while nobody
is on that page.

The network and its password are the OSRP settings `wifi_ssid` and
`wifi_password` (with `radios`, which radios may run), so a host with the
controller's key can change them too (`SET … proof=…`; the password over
USB or Bluetooth LE only, never over TCP, Wi-Fi or Ethernet). The setup page changes them at
the device itself, as a button would: it needs no key, since only who is
in range of the setup access point reaches it (the page is served only
while the access point is open, and only to devices that joined it). A password is empty (an
open network) or 8 to 63 characters. See the ports' READMEs
([ESP32](../ports/espressif/esp32/README.md),
[Pico 2](../ports/raspberrypi/pico2/README.md)).

Holding the board's button for 5 seconds forgets the network, and the
[Bluetooth bonds](bluetooth.md) with it, switches every radio back on
(the setting `radios`), sets Ethernet back to DHCP, clears the controller's key and restarts:

| Board | Button |
| --- | --- |
| ESP32-C3 | BOOT (GPIO 9) |
| ESP32-S3 | BOOT (GPIO 0) |
| Pico 2 W | BOOTSEL |

Once joined, it is `osrp-<uid>.local`, listens on TCP port 7350 and
announces itself by mDNS (`_osrp._tcp`) as `OSRP <name>`, or `OSRP <uid>`
while it has no name, so SlotPilot finds it by its uid.

The controller has one session at a time, whatever the link: the host
whose `HELLO` began it, over USB, TCP or [Bluetooth LE](bluetooth.md),
holds it, and no other host takes it over. While it lasts, every other
`HELLO` is answered `ERR held` (`INFO` says `held=1`), and every other
connection is answered `INFO` and `HELLO` only. The ESP32 keeps up to
three TCP connections, the Pico 2 W two; one more closes the oldest one
that is not active. The controller is safe (the track power off) without
a session, so a session begins safe until its host switches the outputs
on. A session ends with the host's `BYE`, a restart, or 60 seconds after
the host's last line that counts (`INFO` and a `HELLO` not answered `OK`
do not count); a connection that breaks
does not end it, and its host resumes it (`HELLO 1 resume=…`) on a new
connection, which keeps the track powered and closes the TCP connection
or Bluetooth LE link before. A host that lost its session otherwise waits
those 60 seconds, or the controller is restarted.

During a session the controller switches off the radios the session does
not use, so that nobody else can reach it: over USB or Ethernet, Wi-Fi and
Bluetooth LE; over Wi-Fi, Bluetooth LE; over Bluetooth LE, Wi-Fi (and the setup
access point with it). This holds while the session lasts, also while its
connection is broken, and the radios come back 30 seconds after it ends
(`BYE`, or 60 seconds without a line that counts), so the same host can come back first.
USB and Ethernet are never off.
