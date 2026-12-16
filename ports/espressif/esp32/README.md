# OSC on the ESP32-C3 and ESP32-S3

ESP-IDF firmware: GPIO edges stamped in the interrupt (in IRAM, so flash
writes hold up no edge), USB Serial/JTAG,
[Wi-Fi](../../../docs/wifi.md) with a setup access point, TCP on port 7350,
mDNS, [Bluetooth LE](../../../docs/bluetooth.md), storage in NVS, OSRP
settings for the radios, which are switched off while a connection over
another transport is active, Ethernet on boards that have it
([below](#ethernet)), [firmware update](../../../docs/update.md) over
OSRP with rollback, and the [own operation](../../../docs/own-operation.md)
without a host.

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
an artifact, with `build/merged-binary.bin` (`idf.py merge-bin`: everything
`flash` writes in one image for offset 0, which covers NVS as well). A
release has them for every board
([README](../../../README.md#releases)).

USB Serial/JTAG speaks only OSRP: the firmware has no console. Its log
messages (warnings and errors, and a few of its own) go to the active
connection as plain text lines, which hosts drop as they drop the ROM's
boot messages.

The ESP-IDF task watchdog watches the task that runs OSRP: if it hangs
for 5 seconds, the chip restarts (and starts with the track power off,
[own operation](../../../docs/own-operation.md)). That task is what
switches the outputs, so until the watchdog fires they keep their level
and chaos inputs do nothing: a hang can leave the track power on for up
to 5 seconds. The restart is a panic, as after a crash; before it, the
firmware lets go of the outputs (below), with plain register writes
that need neither that task nor any driver.

## Connections, settings and radios

A host reaches the controller over USB, over TCP (by Wi-Fi or Ethernet, up
to three connections at once together; a fourth closes the oldest one that is not active) and over
Bluetooth LE (two links at once, and a third that, once subscribed,
closes the oldest one that is not active, so a host whose link broke
finds room; a stranger who reconnects at once can still delay it over
Bluetooth LE, see [docs/bluetooth.md](../../../docs/bluetooth.md)). One
connection is active at a time, the one of the newest valid `HELLO`; a
`HELLO` on another connection takes over and closes the TCP connection
or Bluetooth LE link that was active ([one host at a
time](../../../docs/wifi.md#one-host-at-a-time)).

The controller has OSRP settings (`SETTINGS`, `SET`; capability
`settings`), in the group "Radio" (and "Ethernet" on boards that have it,
[below](#ethernet)), all taking effect after `RESTART` (`restart=1`):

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

## Ethernet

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

## Firmware update

Capability `update` (OSRP section 8; [firmware update](../../../docs/update.md)):
a host sends `build/osc.bin` over USB (not over TCP or Bluetooth LE) in
blocks of 160 bytes into the app slot the firmware does not run from.
`UPDATE APPLY` refuses an image for another chip or board (its image
mark names the board as `board=` does: `esp32c3`, `esp32s3` or
`esp32-s3-8di-8ro`) and one ESP-IDF finds broken; otherwise the controller restarts into it. The new firmware
starts on trial and is kept at the first line 60 seconds after the
`HELLO` of a host still active (`KEPT`); every reset before that (power,
a crash, the watchdog, the button, the setup page) goes back to the old
firmware (ESP-IDF's bootloader rollback), and it refuses an update
meanwhile (`UPDATE BEGIN` answers `ERR busy`). `HELLO` says `trial=1`
while it is on trial, `trial=0` once kept.

A controller running firmware from before the simplified OSRP is moved
to this firmware by cable (`idf.py flash`, or esptool as in
[firmware update](../../../docs/update.md#esp32-c3-and-esp32-s3)); the
settings, the name and the Bluetooth bonds stay.

## The BOOT button

GPIO 9 on the C3, GPIO 0 on the S3:

- **A press** lets a Bluetooth host pair for two minutes
  ([Bluetooth LE](../../../docs/bluetooth.md)), and is an action at the
  controller: while a host's configuration is in force and no host is
  connected, it ends that configuration and switches the outputs off
  ([own operation](../../../docs/own-operation.md)). Both count as it is
  pressed, not at its release. It never switches the track power on.
- **Holding it 5 seconds** (the press counted already) resets what could
  lock you out: the radio
  settings go back to their defaults (both radios on, no Wi-Fi network, so
  the setup access point opens, unless the controller has an address over
  Ethernet), the Ethernet settings too (DHCP), and every Bluetooth bond
  is forgotten; then the controller restarts. The own operation's
  configuration and the name stay.

The [setup page](../../../docs/wifi.md) changes the Wi-Fi network as the
button does, at the device itself: whoever is in range of the setup
access point can set it, as whoever can press the button can reset it.
The access point opens only while no network is set. It is served only while the access point is open, and only to
the devices that joined it (by the address its DHCP server gave them).

Before every restart the firmware makes itself (`RESTART`, `UPDATE APPLY`,
the button, the setup page), and on a panic (the watchdog above, a crash)
before the chip restarts, it lets go of the outputs: a restart resets
the processor, not the pins or the Waveshare board's relay expander, so
they would otherwise keep their level until the firmware is up again.
The chip's own pins then float, and on the Waveshare board the relays go
off, as at power-up. On a panic this is best effort on the Waveshare
board: the firmware writes the expander by hand on the I2C pins (a few
milliseconds at most, each write tried three times), but a bus or
expander that does not answer, which may be why the firmware hung, keeps
the relays at their level until the firmware is up again and lets them
go at its start.

A pin the controller lets go of (left out of a new configuration, or at
a restart) is an input without pull-up or pull-down, as after a reset.

## Pins

OSRP numbers pins by their GPIO number. Each is offered as input (with
pull-up or pull-down) or output.

**ESP32-C3:** GPIO 1, 3, 4, 5, 6, 7, 10, 20 and 21, GPIO 21 as an input
only. Not offered: GPIO 0 (OSRP has no pin 0), 2 and 8 (strapping pins;
many boards have an LED on 8), 9 (the BOOT button), 11 (flash supply),
12–17 (flash), 18 and 19 (USB). GPIO 20 and 21 are the UART pins, free
because the firmware has no console; the ROM prints its boot messages on
GPIO 21 while the chip starts, so an output there would switch at every
start.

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
TCA9554 I/O expander on I2C. A chaos input therefore switches the relays
within a fraction of a millisecond rather than microseconds. A write the
expander does not take is tried three times at once and then again
every round; if the relays still cannot be switched after a second, the
controller restarts once, which lets every relay go.
Every other GPIO belongs to the board (Ethernet, RS485, LED, clock,
buzzer, SD card). Its [Ethernet](#ethernet) chip, a W5500, is on SPI: SCLK
GPIO 15, MISO 14, MOSI 13, CS 16, INT 12, RST 39 (Waveshare's wiki page and
demo). No other board's build has Ethernet.
