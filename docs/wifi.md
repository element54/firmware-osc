# Wi-Fi setup

On the ESP32-C3, the ESP32-S3 and the Raspberry Pi Pico 2 W.

While no network is set, the controller opens an open access point of
its own, `OSC-<last four digits of the uid>`. Join it and open
http://192.168.4.1/ to enter the network's name and password; the
controller restarts and joins it, and the access point is gone. Once a
network is set, the access point never opens again by itself: when the
network is lost or cannot be found, the controller only keeps trying to
join it (the Pico 2 W every 30 seconds while no Bluetooth host is
connected), so that nobody near the controller can choose another
network. To set another network, use a host (the settings below) or
hold the board's button (below) and start over. On a board with
[Ethernet](../ports/espressif/esp32/README.md#ethernet), Wi-Fi and the
access point are off while the controller has an address over the
cable: to set Wi-Fi up at its page, pull the cable.

The network and its password are the OSRP settings `wifi_ssid` and
`wifi_password` (with `radios`, which radios may run), so a host can
change them too (`SET`; they take effect at the next restart). The setup
page changes them at the device itself, as a button would; it is served
only while the access point is open, and only to devices that joined it.
A password is empty (an open network) or 8 to 63 characters. See the
ports' READMEs ([ESP32](../ports/espressif/esp32/README.md),
[Pico 2](../ports/raspberrypi/pico2/README.md)).

Holding the board's button for 5 seconds forgets the network, and the
[Bluetooth bonds](bluetooth.md) with it, switches every radio back on
(the setting `radios`), sets Ethernet back to DHCP and restarts:

| Board | Button |
| --- | --- |
| ESP32-C3 | BOOT (GPIO 9) |
| ESP32-S3 | BOOT (GPIO 0) |
| Pico 2 W | BOOTSEL |

Once joined, it is `osrp-<uid>.local`, listens on TCP port 7350 and
announces itself by mDNS (`_osrp._tcp`) as `OSRP <name>`, or `OSRP <uid>`
while it has no name, so SlotPilot finds it by its uid.

## One host at a time

One connection at a time is active, whatever the link: the one of the
newest valid `HELLO`, over USB, TCP or [Bluetooth LE](bluetooth.md). A
`HELLO` on another connection takes over: the controller closes the TCP
connection or Bluetooth LE link that was active (a USB link stays open,
no longer active). Taking over switches nothing: the outputs stay as
they are. On a connection that is not active the controller answers
`HELLO` only. The ESP32 keeps up to three TCP connections, the Pico 2 W
two; one more closes the oldest one that is not active, so a host whose
connection broke unnoticed (Wi-Fi gone for a moment) finds room again.
The end of a connection changes nothing either: a host's configuration
stays in force and the controller keeps its events until the host comes
back, or someone acts at the controller ([own operation](own-operation.md)).

Over TCP the controller keeps up to 4 KB (ESP32) or 8 KB (Pico 2 W) per
connection waiting to go out. A host that reads slowly, or one that
comes back to more events than that, gets as many whole lines as fit, in
order, and none after the first left out; the next tick shows the host
that more wait, so it acknowledges what it took in and sends `START`
again for the rest, as the
[specification](https://github.com/element54/osrp#44-events) asks of every host.
A host that takes nothing of what waits for 3 s is taken for gone: the
controller closes its connection (both ports alike).

While a connection is active the controller switches off the radios it
does not use, so that nobody else reaches it during a race: over USB or
Ethernet, Wi-Fi and Bluetooth LE; over Wi-Fi, Bluetooth LE; over
Bluetooth LE, Wi-Fi (and the setup access point with it). The radios
come back 30 seconds after no connection is active any more (`BYE`, or
the connection closed), so the same host can come back first. A
connection that breaks without the controller noticing stays active,
so its host comes back over the radio still on. USB and Ethernet are
never off.
