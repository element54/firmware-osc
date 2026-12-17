# Ethernet

On the Waveshare board (a W5500 on SPI). There is nothing to switch on:
plug in the cable, and the controller is on the network as over Wi-Fi.

- **Same as Wi-Fi:** the same TCP port 7350 and the same mDNS name.
- **Always on:** the setting `radios` does not touch it, and it stays on
  whichever connection is active, as USB does.

## The address

### By DHCP

The address comes by DHCP. If no server answers within 6 seconds:

1. The controller takes a link-local address (169.254.x.x) after asking
   whether another device has it, so a cable straight to a computer
   works too.
2. It goes on asking for DHCP: an address from a server that appears
   later replaces it.
3. That ends the TCP connections made to the link-local address; the
   host connects again at the new one and goes on.

### Fixed

Or the address is fixed, by these settings (group "Ethernet"; taking
effect after a restart, as for the radios):

| Key | Type | What |
| --- | --- | --- |
| `eth_address` | text, 15 bytes | A fixed IPv4 address; empty (at first): DHCP, or link-local. |
| `eth_netmask` | text, 15 bytes | Its netmask, 255.0.0.0 to 255.255.255.252; 255.255.255.0 at first. |
| `eth_gateway` | text, 15 bytes | The router, another address in the same network; empty for none. |

- `SET` refuses settings that do not fit together (`bad_args`, with the
  reason).
- While `eth_address` is empty the other two are not used.

## Wi-Fi gives way to the cable

While the controller has an address over Ethernet, Wi-Fi is off, the
setup access point too. Bluetooth LE is not affected.

| When | What happens |
| --- | --- |
| At start | Wi-Fi waits 5 seconds for a cable, and with one up to 12 seconds for an address. |
| The cable is pulled | Wi-Fi comes back 5 seconds later; if the cable is back by then, it again waits for the address. |
| A cable is plugged in during an active connection over Wi-Fi | The connection keeps Wi-Fi on until it ends. |
| The cable of an active connection over Ethernet is pulled | The connection stays active until the controller notices that it broke, and the radios stay off until 30 seconds after that. |

## Limits

- Ethernet is TCP for OSRP: a firmware update does not go over it
  ([firmware update](update.md)).
- An Ethernet chip that does not answer is logged, and the controller
  goes on with Wi-Fi.
