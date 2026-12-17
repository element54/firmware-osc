# Ethernet

On the Waveshare board (a W5500 on SPI). There is nothing to switch on:
plug in the cable, and the controller is on the network as over Wi-Fi, on
the same TCP port 7350 and with the same mDNS name. The setting `radios`
does not touch it, and it stays on whichever connection is active, as USB
does.

**The address** comes by DHCP. If no server answers within 6 seconds, the
controller takes a link-local one (169.254.x.x) after asking whether
another device has it, so a cable straight to a computer works too, and
goes on asking for DHCP: an address from a server that appears later
replaces it. That ends the TCP connections made to the link-local address;
the host connects again at the new one and goes on. Or the address is
fixed, by these settings (group "Ethernet"; taking effect after a
restart, as for the radios):

| Key | Type | What |
| --- | --- | --- |
| `eth_address` | text, 15 bytes | A fixed IPv4 address; empty (at first): DHCP, or link-local. |
| `eth_netmask` | text, 15 bytes | Its netmask, 255.0.0.0 to 255.255.255.252; 255.255.255.0 at first. |
| `eth_gateway` | text, 15 bytes | The router, another address in the same network; empty for none. |

`SET` refuses settings that do not fit together (`bad_args`, with the
reason). While `eth_address` is empty the other two are not used.

**Wi-Fi gives way to the cable.** While the controller has an address over
Ethernet, Wi-Fi is off, the setup access point too; Bluetooth LE is not
affected. At start, Wi-Fi waits 5 seconds for a cable, and with one up to
12 seconds for an address. After the cable is pulled, Wi-Fi comes back 5
seconds later; if the cable is back by then, it again waits for the
address. An active connection over Wi-Fi keeps Wi-Fi on until it ends,
also when a cable is plugged in meanwhile. A connection over Ethernet
stays active after its cable is pulled until the controller notices that
it broke, and the radios stay off until 30 seconds after that.

Ethernet is TCP for OSRP: a firmware update does not go over it. An
Ethernet chip that does not answer is logged, and the controller goes on
with Wi-Fi.
