# The board's button and settings

## ESP32-C3 and ESP32-S3: the BOOT button

GPIO 9 on the C3, GPIO 0 on the S3:

- **A press** lets a Bluetooth host pair for two minutes
  ([Bluetooth LE](../using/bluetooth.md)), and is an action at the
  controller: while a host's configuration is in force and no host is
  connected, it ends that configuration and switches the outputs off
  ([own operation](../using/own-operation.md)). Both count as it is
  pressed, not at its release. It never switches the track power on.
- **Holding it 5 seconds** (the press counted already) resets what could
  lock you out: the radio
  settings go back to their defaults (both radios on, no Wi-Fi network, so
  the setup access point opens, unless the controller has an address over
  Ethernet), the Ethernet settings too (DHCP), and every Bluetooth bond
  is forgotten; then the controller restarts. The own operation's
  configuration and the name stay.

The [setup page](../using/wifi.md) changes the Wi-Fi network as the
button does, at the device itself: whoever is in range of the setup
access point can set it, as whoever can press the button can reset it.
The access point opens only while no network is set. It is served only while the access point is open, and only to
the devices that joined it (by the address its DHCP server gave them).

## Raspberry Pi Pico 2 and Pico 2 W

The Pico 2 W offers OSRP's `settings` with OSC's radio settings, all
taking effect after a restart (`RESTART`): `radios` (`wifi`, `ble`; USB
always works), `wifi_ssid` and `wifi_password` (a secret, never sent by
the controller). The Pico 2 has no settings.

At the device itself:

- Pico 2 W: the [setup page](../using/wifi.md) sets the Wi-Fi
  network and password; the setup access point opens only while no
  network is set, and the page is served only to requests sent to its
  address from its own subnet (not the joined network's);
- the BOOTSEL button: a press is an action at the controller as it is
  pressed, not at its release (while a host's configuration is in force
  and no host is connected, it ends that configuration and switches the
  outputs off; [own operation](../using/own-operation.md)), and on
  the Pico 2 W also lets a Bluetooth host pair for two minutes; on the
  Pico 2 W, holding it 5 seconds (the press counted already) forgets the
  Wi-Fi network, switches every radio on again (`radios`), forgets the
  Bluetooth bonds and restarts.
