# Connections and radios

How many connections a port keeps, the radio and Ethernet settings, which radios stay on, and the Bluetooth LE pairing rule. The shared code is in `lib/osc-core/` (`radios.hpp`, `ethernet.hpp`, `ble.hpp`; [core.md](core.md)); each port's side is in [port-esp32.md](port-esp32.md) and [port-pico2.md](port-pico2.md).

Sections:

- [Connections per transport](#connections-per-transport)
- [Radio and Ethernet settings, `RadioPlan`](#radio-and-ethernet-settings-radioplan)
- [Settings per port](#settings-per-port)
- [Bluetooth LE pairing](#bluetooth-le-pairing)

## Connections per transport

- `count(Transport)` gives the connections open over a transport.
- `to_close(Transport, kept)` gives the one to close (`oldest_inactive(Transport)`) when a new connection finds no room among `kept`.

## Radio and Ethernet settings, `RadioPlan`

### Radio settings

OSC's own settings are `radio_settings(wifi, ble)`:

- `radios`, `wifi_ssid`, `wifi_password`, all `restart=1`, group "Radio";
- checked by `refuse_radio_settings`, and by the port `RadioSettingsPort`, which refuses with it.

The device's name is no setting; `NAME` sets it.

### `RadioPlan`

`RadioPlan` (`radios.hpp`) gives the radios to keep on while a connection is active, on top of `allowed_radios(setting("radios"))`:

| Active connection | Radios |
| --- | --- |
| USB | Wi-Fi and Bluetooth off |
| TCP | Bluetooth off |
| Bluetooth LE | Wi-Fi off |
| none | back 30 s after no connection is active |

A port with Ethernet calls its other overload, with:

- the `Medium` of the active connection (`Usb`, `Ethernet`, `Wifi`, `Ble`; Ethernet: both radios off);
- the `Cable` (chip present, link, address).

Wi-Fi then:

- is off while the cable has an address;
- waits `kCableWithin` (5 s) for a cable, at start and after it is pulled;
- waits `kAddressWithin` (12 s) for an address with the cable in;
- stays on under an active connection over Wi-Fi until `kWifiLinger` (1 s, for the answer to `BYE`) after it ends.

### Ethernet settings

`ethernet.hpp` has the rest a port with Ethernet needs:

- `ethernet_settings()`: `eth_address`, `eth_netmask`, `eth_gateway`, group "Ethernet", `restart=1`; an empty address means DHCP;
- `refuse_ethernet_settings`;
- `NetworkSettingsPort`, which refuses for radios and Ethernet;
- `fixed_address`;
- `LinkLocalFallback`: after 6 s without an address it says which 169.254.x.x to probe by ARP, three times, and then to take.

## Settings per port

| Port | Settings |
| --- | --- |
| ESP32, Pico 2 W | The core's settings: `radio_settings` for their radios, the Wi-Fi network among them, `settings` in their storage. They switch radios by `RadioPlan`, keep several TCP connections and two BLE links and send `ble::scan_response` ([core.md](core.md#bluetooth-le)). |
| Due, Pico 2 | No radio, hence no settings. |

## Bluetooth LE pairing

The pairing rule of both ports (`osc::ble::Pairing`):

- Just Works, bonded.
- Allowed only while no host is bonded, or for two minutes after a press of the board's button (counted at the press).
- Holding the button 5 s sets the settings to their defaults (`Device::reset_settings`: `radios` back to every radio, no Wi-Fi network, and on the Waveshare board the Ethernet settings), forgets bonds and restarts.

The OSRP specification (section 3.2) asks for this rule, with a pairing window of at most two minutes opened at the device and bonds cleared only there. Which button and gestures is this firmware's choice (documented in [`docs/user/src/using/bluetooth.md`](../user/src/using/bluetooth.md) and [`button-and-settings.md`](../user/src/using/button-and-settings.md)).
