# OSC on the ESP32-C3 and ESP32-S3

ESP-IDF firmware: GPIO edges stamped in the interrupt, USB Serial/JTAG,
[Wi-Fi](../../../docs/wifi.md) with a setup access point, TCP on port 7350,
mDNS, [Bluetooth LE](../../../docs/bluetooth.md), storage in NVS, OSRP
settings for the radios, which are switched off during a session over
another transport, Ethernet on boards that have it
([below](#ethernet)), and [firmware update](../../../docs/update.md) over
OSRP with rollback.

## Building and flashing

Needs [ESP-IDF](https://docs.espressif.com/projects/esp-idf/) 6.1 or
newer. The mDNS component, and for the ESP32-S3 the driver of the Ethernet
chip W5500, are fetched from the ESP Component Registry on the first build
(`dependencies.lock.<target>`, one per chip, pins their versions).

```sh
. $IDF_PATH/export.sh
cd ports/espressif/esp32
idf.py set-target esp32c3     # once; esp32s3 for an ESP32-S3
idf.py build
idf.py -p /dev/ttyACM0 flash  # the chip's own USB port
```

`flash` writes the bootloader, the partition table (`partitions.csv`: two
app slots of 1984 KB on 4 MB of flash; larger flash stays unused), the
initial `otadata` and the app into `ota_0`, and leaves NVS as it is. The
first installation needs this once by cable; after that a host updates it
over OSRP
([firmware update](../../../docs/update.md)).

Changing the chip means a new `set-target` (it starts the build afresh).
CI builds both in Espressif's `espressif/idf` image and keeps the binaries as
an artifact.

USB Serial/JTAG speaks only OSRP: the firmware has no console. Its log
messages (warnings and errors, and a few of its own) reach the host as OSRP
log lines; the ROM's boot messages are not OSRP lines and hosts drop them.

## Connections, settings and radios

A host reaches the controller over USB, over TCP (by Wi-Fi or Ethernet, up
to three connections at once together; a fourth closes the oldest one that is not active) and over
Bluetooth LE (two links at once, and a third that, once subscribed,
closes the oldest one that is not active, so the session's host finds
room; a stranger who reconnects at once can still delay it over Bluetooth
LE, see [docs/bluetooth.md](../../../docs/bluetooth.md)). One host holds the session at a time:
only its `HELLO` makes its connection the active one, every other
connection is answered `INFO` and `HELLO` only, and a `HELLO` that would
begin another session is answered `ERR held` until it ends (`BYE`, a
restart, or 60 seconds after the host's last line that counts, which
`INFO` and a `HELLO` not answered `OK` are not; a broken connection
does not end it, its host resumes it on a new one).

The controller has OSRP settings (`SETTINGS`, `SET`; capability
`settings`), in the group "Radio" (and "Ethernet" on boards that have it,
[below](#ethernet)), all needing a key and a proof (`auth=1`) and taking
effect after `RESTART` (`restart=1`):

| Key | Type | What |
| --- | --- | --- |
| `radios` | set of `wifi`, `ble` | The radios that may run; both at first. USB always works. |
| `wifi_ssid` | text, 32 bytes | The Wi-Fi network; empty opens the setup access point. |
| `wifi_password` | secret, 63 bytes | Its password: empty for an open network, else 8 to 63 bytes. Never sent over TCP. |

A host sets the key with `KEY set` over USB only; TCP and Bluetooth LE
refuse it. Without a key, none of these settings can be changed over OSRP
and the firmware cannot be updated; the setup page and the BOOT button
still work.

They are kept in NVS (namespace `osc`, key `settings`) with the
configuration, the name and the key (`cfg`, `name`, `key`).

While a host holds a session, the controller switches off the radios that
session does not use, so that nobody else stops a race: a session over USB
or Ethernet switches Wi-Fi and Bluetooth LE off, one over Wi-Fi
Bluetooth LE, one over Bluetooth LE Wi-Fi, also while its connection is broken. They come back
30 seconds after the session ends. Wi-Fi is stopped (`esp_wifi_stop`, its TCP connections and the setup
access point with it) and started again; Bluetooth LE stops advertising
and disconnects its links, while the Bluetooth controller stays on. A
radio that `radios` leaves out is never started.

## Ethernet

On the Waveshare board (a W5500 on SPI). There is nothing to switch on:
plug in the cable, and the controller is on the network as over Wi-Fi, on
the same TCP port 7350 and with the same mDNS name. The setting `radios`
does not touch it, and it stays on during every session, as USB does.

**The address** comes by DHCP. If no server answers within 6 seconds, the
controller takes a link-local one (169.254.x.x) after asking whether
another device has it, so a cable straight to a computer works too, and
goes on asking for DHCP: an address from a server that appears later
replaces it. That ends the TCP connections made to the link-local address;
the session goes on, and its host resumes it at the new one. Or the address
is fixed, by these settings (group "Ethernet"; a key, a proof and a
restart, as for the radios):

| Key | Type | What |
| --- | --- | --- |
| `eth_address` | text, 15 bytes | A fixed IPv4 address; empty (at first): DHCP, or link-local. |
| `eth_netmask` | text, 15 bytes | Its netmask, 255.0.0.0 to 255.255.255.252; 255.255.255.0 at first. |
| `eth_gateway` | text, 15 bytes | The router, another address in the same network; empty for none. |

`SET END` refuses settings that do not fit together (`bad_args`, with the
reason). While `eth_address` is empty the other two are not used.

**Wi-Fi gives way to the cable.** While the controller has an address over
Ethernet, Wi-Fi is off, the setup access point too; Bluetooth LE is not
affected. At start, Wi-Fi waits 5 seconds for a cable, and with one up to
12 seconds for an address. After the cable is pulled, Wi-Fi comes back 5
seconds later; if the cable is back by then, it again waits for the
address. A session over Wi-Fi keeps Wi-Fi on until it ends, also when a
cable is plugged in meanwhile. A session over Ethernet ends as any other:
after its cable is pulled the radios stay off until it expires (60 seconds
after its host's last line that counts) and 30 seconds more, as over USB.

Ethernet is TCP for OSRP: the key cannot be set and the Wi-Fi password not
be sent over it. An Ethernet chip that does not answer is logged, and the
controller goes on with Wi-Fi.

## Firmware update

Capability `update` (OSRP section 8; [firmware update](../../../docs/update.md)):
a host with the key sends `build/osc.bin` over USB, TCP or Bluetooth LE in
blocks of 160 bytes into the app slot the firmware does not run from.
`UPDATE APPLY` refuses an image for another chip or board (its image
mark names the board as `board=` does: `esp32c3`, `esp32s3` or
`esp32-s3-8di-8ro`) and one ESP-IDF finds broken; otherwise the controller restarts into it. The new firmware
starts on trial and keeps itself once a host has held a session with it
(a valid `HELLO`) 30 seconds without a break and without a watchdog strike, or ended one
with `BYE` (`osc::KeepRule`); every reset before that (power, a crash, the button, the setup
page) goes back to the old firmware (ESP-IDF's bootloader rollback), and
it refuses an update meanwhile (`UPDATE BEGIN` answers `ERR busy`).
`HELLO` and `INFO` say `trial=1` while it is on trial, `trial=0` once kept.

## The BOOT button

GPIO 9 on the C3, GPIO 0 on the S3:

- **A short press** lets a Bluetooth host pair for two minutes
  ([Bluetooth LE](../../../docs/bluetooth.md)).
- **Holding it 5 seconds** resets what could lock you out: the radio
  settings go back to their defaults (both radios on, no Wi-Fi network, so
  the setup access point opens, unless the controller has an address over
  Ethernet), the Ethernet settings too (DHCP), the key is cleared (OSRP section 7.2: a
  forgotten key) and every Bluetooth bond is forgotten; then the
  controller restarts. The configuration and the name stay.

The [setup page](../../../docs/wifi.md) changes the Wi-Fi network as the
button does, at the device itself and without a proof: whoever is in range
of the setup access point can set it, as whoever can press the button can
reset it. It is served only while the access point is open, and only to
the devices that joined it (by the address its DHCP server gave them).

Before every restart the firmware makes itself (`RESTART`, `UPDATE APPLY`,
the button, the setup page) it lets go of the outputs: on the Waveshare
board the relays go off then, as at power-up, instead of keeping their
level until the firmware is up again.

## Pins

OSRP numbers pins by their GPIO number. Each is offered as input (with
pull-up or pull-down) or output.

**ESP32-C3:** GPIO 1, 3, 4, 5, 6, 7, 10, 20 and 21. Not offered: GPIO 0
(OSRP has no pin 0), 2 and 8 (strapping pins; many boards have an LED on 8),
9 (the BOOT button), 11 (flash supply), 12–17 (flash), 18 and 19 (USB).
GPIO 20 and 21 are the UART pins, free because the firmware has no
console.

**ESP32-S3:** GPIO 1, 2, 4–18, 21, 39–42 and 47. Not offered: GPIO 0 (OSRP
has no pin 0; also the BOOT button), 3, 45 and 46 (strapping pins), 19 and
20 (USB), 26–32 (flash), 33–37 (octal flash or PSRAM on many modules), 38
and 48 (the RGB LED of DevKitC-1 boards), 43 and 44 (UART0: the DevKitC-1's
USB-UART bridge is wired to them, and the ROM prints its boot messages on
43 while the chip starts). Modules with 1.8 V flash (e.g. N16R16VA) run
GPIO 47 at 1.8 V.

## Boards

Boards with inputs and relays of their own are chosen when building
(`menuconfig`, "OSC board", or a defaults file in `boards/`).

**Waveshare ESP32-S3-ETH-8DI-8RO and ESP32-S3-POE-ETH-8DI-8RO** (the same
pins; module ESP32-S3-WROOM-1U-N16R8; `board=esp32-s3-8di-8ro`): built with

```sh
idf.py -D SDKCONFIG_DEFAULTS="sdkconfig.defaults;boards/waveshare-eth-8di-8ro.defaults" \
  set-target esp32s3 build
```

it offers its digital inputs DI1–DI8 as pins 4–11 (inputs only, with
pull-up; an energised input reads `L`, so wire them active low) and its
relays 1–8 as pins 49–56 (outputs only, `H` = relay on), which sit on a
TCA9554 I/O expander on I2C. A link from an input to a relay therefore
switches within a fraction of a millisecond rather than microseconds.
Every other GPIO belongs to the board (Ethernet, RS485, LED, clock,
buzzer, SD card). Its [Ethernet](#ethernet) chip, a W5500, is on SPI: SCLK
GPIO 15, MISO 14, MOSI 13, CS 16, INT 12, RST 39 (Waveshare's wiki page and
demo). No other board's build has Ethernet.
