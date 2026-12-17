# The board's button and settings

What a press and a long hold of the board's button do, and which
settings each board has. The Arduino Due has no such button and no
settings.

| Board | Button | Press | Hold 5 seconds |
| --- | --- | --- | --- |
| ESP32-C3 | BOOT (GPIO 9) | pairing window, action at the controller | radio settings to their defaults, forgets the bonds, restarts |
| ESP32-S3 | BOOT (GPIO 0) | pairing window, action at the controller | radio settings to their defaults, forgets the bonds, restarts |
| Waveshare ESP32-S3-ETH-8DI-8RO | BOOT (GPIO 0) | pairing window, action at the controller | radio and Ethernet settings to their defaults, forgets the bonds, restarts |
| Pico 2 W | BOOTSEL | pairing window, action at the controller | radio settings to their defaults, forgets the bonds, restarts |
| Pico 2 | BOOTSEL | action at the controller | — |

## ESP32-C3 and ESP32-S3: the BOOT button

GPIO 9 on the C3, GPIO 0 on the S3.

### A press

- It lets a Bluetooth host pair for two minutes ([Bluetooth
  LE](../using/bluetooth.md)).
- It is an action at the controller: while a host's configuration is in
  force and no host is connected, it ends that configuration and
  switches the outputs off ([own operation](../using/own-operation.md)).
- Both count as it is pressed, not at its release.
- It never switches the track power on.

### Holding it 5 seconds

The press is counted already. Holding it resets what could lock you
out, then the controller restarts:

- the radio settings go back to their defaults: both radios on, no Wi-Fi
  network, so the setup access point opens (unless the controller has an
  address over Ethernet);
- on the Waveshare board the Ethernet settings too (DHCP);
- every Bluetooth bond is forgotten.

The own operation's configuration and the name stay.

### The setup page

The [setup page](../using/wifi.md) changes the Wi-Fi network as the
button does, at the device itself: whoever is in range of the setup
access point can set it, as whoever can press the button can reset it.

- The access point opens only while no network is set.
- The page is served only while the access point is open, and only to
  the devices that joined it (by the address its DHCP server gave them).

## Raspberry Pi Pico 2 and Pico 2 W

### Settings

The Pico 2 W offers OSRP's `settings` with OSC's radio settings, all
taking effect after a restart (`RESTART`):

- `radios` (`wifi`, `ble`; USB always works);
- `wifi_ssid` and `wifi_password` (a secret, never sent by the
  controller).

The Pico 2 has no settings.

### At the device itself

- **Setup page (Pico 2 W):** the [setup page](../using/wifi.md) sets the
  Wi-Fi network and password. The setup access point opens only while no
  network is set, and the page is served only to requests sent to its
  address from its own subnet (not the joined network's).
- **BOOTSEL, a press:** an action at the controller as it is pressed, not
  at its release: while a host's configuration is in force and no host
  is connected, it ends that configuration and switches the outputs off
  ([own operation](../using/own-operation.md)). On the Pico 2 W it also
  lets a Bluetooth host pair for two minutes.
- **BOOTSEL, held 5 seconds (Pico 2 W):** the press is counted already.
  It sets the radio settings back to their defaults (both radios on, no
  Wi-Fi network), forgets the Bluetooth bonds and restarts.
