# Connecting a host

How a host reaches the controller, how many connections each board
takes, and which radios it switches off while a connection is active.
One connection is active at a time ([one host at a
time](../using/wifi.md#one-host-at-a-time)).

| Board | USB | TCP | Bluetooth LE |
| --- | --- | --- | --- |
| ESP32-C3, ESP32-S3 | yes | by Wi-Fi or Ethernet, three connections | two links, a third makes room |
| Pico 2 W | yes | by Wi-Fi, two connections | two links |
| Pico 2, Arduino Due | yes | — | — |

## ESP32-C3 and ESP32-S3

### Connections

A host reaches the controller:

- **over USB;**
- **over TCP** (by Wi-Fi or Ethernet): up to three connections at once
  together; a fourth closes the oldest one that is not active;
- **over Bluetooth LE:** two links at once, and a third that, once
  subscribed, closes the oldest one that is not active, so a host whose
  link broke finds room. A stranger who reconnects at once can still
  delay it over Bluetooth LE (see [Bluetooth
  LE](../using/bluetooth.md)).

One connection is active at a time, the one of the newest valid
`HELLO`. A `HELLO` on another connection takes over and closes the TCP
connection or Bluetooth LE link that was active ([one host at a
time](../using/wifi.md#one-host-at-a-time)).

### Settings

The controller has OSRP settings (`SETTINGS`, `SET`; capability
`settings`), in the group "Radio" (and "Ethernet" on boards that have
it, [Ethernet](ethernet.md)), all taking effect after `RESTART`
(`restart=1`):

| Key | Type | What |
| --- | --- | --- |
| `radios` | set of `wifi`, `ble` | The radios that may run; both at first. USB always works. |
| `wifi_ssid` | text, 32 bytes | The Wi-Fi network; empty opens the setup access point. |
| `wifi_password` | secret, 63 bytes | Its password: empty for an open network, else 8 to 63 bytes. Never sent by the controller. |

They are kept in NVS (namespace `osc`, key `settings`) with the name and
the configuration of the own operation (`name`, `own`).

> **Note:** Earlier firmware's `cfg` and `key` are erased at the start.

### Radios off during a connection

While a connection is active, the controller switches off the radios it
does not use, so that nobody else stops a race:

| Active connection over | Switched off |
| --- | --- |
| USB or Ethernet | Wi-Fi and Bluetooth LE |
| Wi-Fi | Bluetooth LE |
| Bluetooth LE | Wi-Fi |

- They come back 30 seconds after no connection is active any more.
- Wi-Fi is stopped (`esp_wifi_stop`, its TCP connections and the setup
  access point with it) and started again.
- Bluetooth LE stops advertising and disconnects its links, while the
  Bluetooth controller stays on.
- A radio that `radios` leaves out is never started.

## Raspberry Pi Pico 2 W

### Connections

- **TCP** takes two connections at once; a third closes the oldest one
  that is not active.
- **Bluetooth LE** takes two links. While both are taken, the oldest one
  that is not active is disconnected 10 seconds after it subscribed, so
  a slot comes free for a host at least every 10 seconds (BTstack takes
  no third link to make room with at once). A stranger who reconnects at
  once can still win it ([Bluetooth LE](bluetooth.md)).
- **USB** always works.

### Radios off during a connection

While a connection is active, the radios it does not use are off, so
nobody else reaches the controller to stop a race:

| Active connection over | Switched off |
| --- | --- |
| USB | Wi-Fi and Bluetooth LE |
| TCP | Bluetooth LE |
| Bluetooth LE | Wi-Fi |

- 30 seconds after no connection is active any more (`BYE`, or the
  connection closed) they come back, so the same host can return.
- A connection over a radio that is off is refused, also one that
  Bluetooth LE takes while core 0 is blocked.
- Radios left out of `radios` stay off.

### Joining the network blocks core 0

- Joining the network again after the radios come back takes a few
  seconds and blocks core 0, Bluetooth LE and the button with it, for up
  to 20 seconds.
- A lost network is tried again every 30 seconds while no Bluetooth host
  is connected.

> **Note:** Arduino-Pico's Wi-Fi joins only blocking, and gives up on a
> network once its time-out runs out, so a shorter one would lose slow
> networks.
