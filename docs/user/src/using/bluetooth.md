# Bluetooth LE

The ESP32-C3, the ESP32-S3 and the Raspberry Pi Pico 2 W speak OSRP over
Bluetooth LE as well. A host pairs once, then connects like over any
other link; one connection is active at a time.

## Overview

- **Beside Wi-Fi:** Bluetooth LE runs with [Wi-Fi](wifi.md) on at the
  same time until a host is active over one of them (see [the host's
  side](#the-hosts-side)).
- **Advertising:** the controller advertises the OSRP service
  (`e851b854-500b-458e-b8c2-f2f49bc8574d`) under the name `OSRP <name>`,
  or `OSRP <uid>` while it has no name.
- **Scan response:** it begins with the service data OSRP section 3.2
  asks for (the uid), so a host tells controllers apart before
  connecting.
- **Links:** two links can be connected at once, so that a host can come
  back before the controller notices that its link broke. One connection
  is active at a time.

### Room for a host that comes back

So that a host whose link broke unnoticed finds room beside a stranger's
link, the controller makes room as for TCP:

| Board | How it makes room |
| --- | --- |
| ESP32 | It takes a third link, and once it has subscribed disconnects the oldest link that is not active. |
| Pico 2 W | Its Bluetooth stack takes no third link. While both links are taken, it disconnects the oldest link that is not active 10 seconds after it subscribed, so a slot comes free at least every 10 seconds. |

> **Note:** This is no guarantee. A stranger who connects again at once,
> or connects without subscribing (held up to 5 seconds), can win the
> race for the free slot. So over Bluetooth LE a determined stranger
> nearby can delay a host coming back, as one could by jamming the radio.
> USB always works.

## Pairing

The OSRP characteristics need an encrypted link, so a host pairs with the
controller once and is bonded. The controller keeps the keys: in NVS on
the ESP32, in the reserved flash area on the Pico 2 W, where flashing new
firmware leaves them.

The controller has no display or keys, so pairing is "Just Works" and
cannot tell its owner from a stranger. It therefore lets a host pair
only:

- **while no host is bonded yet:** the first host pairs without more ado;
- **for two minutes after a press** of the board's button (BOOT on the
  ESP32, BOOTSEL on the Pico 2 W), counted as it is pressed, not at its
  release: for a second host, or one that lost its bond. The press also
  counts as an action at the controller ([own
  operation](own-operation.md)).

Otherwise a pairing request is refused and the link disconnected (on the
ESP32: a link that has not encrypted with a bond 5 seconds after
connecting).

The controller asks for security as soon as a host connects. Most
systems ask to pair then, or when the host first subscribes to the
controller's characteristic.

> **Note:** On the Pico 2 W pairing is LE legacy pairing (the Bluetooth
> stack of the Arduino-Pico core is built without LE Secure
> Connections): whoever records the pairing can derive its keys. Pair
> where nobody listens; the pairing window keeps that to the moments you
> choose.

## Forgetting the bonds

Holding the button for 5 seconds:

- forgets every bonded host;
- sets the radio settings back to their defaults (both radios on, no
  Wi-Fi network), on the Waveshare board also the Ethernet settings
  (DHCP);
- restarts. The next host then pairs freely.

Remove the controller from the host's Bluetooth devices too, or it keeps
trying its old keys.

## The host's side

### Characteristics

| Direction | UUID | Kind |
| --- | --- | --- |
| From the device (the host subscribes) | `c8fb700f-9b9b-4979-a065-a26059653a9d` | notify |
| To the device (the host writes lines) | `9c590e76-ae06-46bb-93cc-816239508219` | write without response |

- Both are byte streams: lines are split into pieces of the negotiated
  MTU less 3 bytes (the controller asks for an MTU of 247) and joined at
  the line end.
- Subscribing counts as a new connection, which becomes the active one
  with a valid `HELLO`, as every connection does
  ([Wi-Fi](wifi.md#one-host-at-a-time)).
- What a host writes before it subscribed is dropped.
- A link that has not subscribed on an encrypted link within 5 seconds
  (30 seconds while the pairing window is open) is disconnected.

### Events waiting

The device keeps up to 4 KB per link waiting to go out. After a host was
away for a while, more events may wait than that:

1. The response to `START` comes with as many whole events as fit, in
   order.
2. The next tick shows the host that more wait.
3. The host acknowledges what it took in and sends `START` again for the
   rest, as the
   [specification](https://github.com/element54/osrp#44-events) asks of
   every host.

### Radios off during a connection

- While a connection over USB or TCP is active, the controller switches
  Bluetooth LE off (no advertising, no links) until 30 seconds after no
  connection is active any more ([Wi-Fi](wifi.md#one-host-at-a-time)).
- While a connection over Bluetooth LE is active, Wi-Fi is off instead.
- The setting `radios` can leave Bluetooth LE off for good.

### Pico 2 W: Bluetooth and Wi-Fi share a core

On the Pico 2 W, Bluetooth shares core 0 with Wi-Fi, and trying to join
the stored network blocks that core for up to 20 seconds. So while a
Bluetooth host is connected, the controller does not try the network
again.

While it blocks, the Bluetooth stack still runs: a host may connect then,
but over a radio that an active connection has switched off its
connection is refused at once.
