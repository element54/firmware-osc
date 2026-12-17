# Connecting a host

## ESP32-C3 and ESP32-S3

A host reaches the controller over USB, over TCP (by Wi-Fi or Ethernet, up
to three connections at once together; a fourth closes the oldest one that is not active) and over
Bluetooth LE (two links at once, and a third that, once subscribed,
closes the oldest one that is not active, so a host whose link broke
finds room; a stranger who reconnects at once can still delay it over
Bluetooth LE, see [Bluetooth LE](../using/bluetooth.md)). One
connection is active at a time, the one of the newest valid `HELLO`; a
`HELLO` on another connection takes over and closes the TCP connection
or Bluetooth LE link that was active ([one host at a
time](../using/wifi.md#one-host-at-a-time)).

The controller has OSRP settings (`SETTINGS`, `SET`; capability
`settings`), in the group "Radio" (and "Ethernet" on boards that have it,
[Ethernet](ethernet.md)), all taking effect after `RESTART` (`restart=1`):

| Key | Type | What |
| --- | --- | --- |
| `radios` | set of `wifi`, `ble` | The radios that may run; both at first. USB always works. |
| `wifi_ssid` | text, 32 bytes | The Wi-Fi network; empty opens the setup access point. |
| `wifi_password` | secret, 63 bytes | Its password: empty for an open network, else 8 to 63 bytes. Never sent by the controller. |

They are kept in NVS (namespace `osc`, key `settings`) with the name and
the configuration of the own operation (`name`, `own`). Earlier firmware's
`cfg` and `key` are erased at the start.

While a connection is active, the controller switches off the radios it
does not use, so that nobody else stops a race: one over USB or Ethernet
switches Wi-Fi and Bluetooth LE off, one over Wi-Fi Bluetooth LE, one
over Bluetooth LE Wi-Fi. They come back 30 seconds after no connection is
active any more. Wi-Fi is stopped (`esp_wifi_stop`, its TCP connections and the setup
access point with it) and started again; Bluetooth LE stops advertising
and disconnects its links, while the Bluetooth controller stays on. A
radio that `radios` leaves out is never started.

## Raspberry Pi Pico 2 W

While a connection is active, the radios it does not use are off, so
nobody else reaches the controller to stop a race: over USB Wi-Fi and
Bluetooth LE are off, over TCP Bluetooth LE, over Bluetooth LE Wi-Fi.
30 seconds after no connection is active any more (`BYE`, or the
connection closed) they come back, so the same host can return; joining
the network again then takes a few seconds and blocks core 0, Bluetooth
LE and the button with it, for up to 20 seconds (Arduino-Pico's Wi-Fi
joins only blocking, and gives up on a network once its time-out runs
out, so a shorter one would lose slow networks). A lost network is tried
again every 30 seconds while no Bluetooth host is connected. A
connection over a radio that is off is refused, also one that Bluetooth
LE takes while core 0 is blocked. Radios left out of `radios` stay off.
TCP takes two connections at once (a third closes the oldest one that is
not active), Bluetooth LE two links; while both are taken, the oldest
one that is not active is disconnected 10 seconds after it subscribed,
so a slot comes free for a host at least every 10 seconds (BTstack takes
no third link to make room with at once); a stranger who reconnects at
once can still win it ([Bluetooth LE](bluetooth.md)).
USB always works.
