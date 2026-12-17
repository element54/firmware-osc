# Troubleshooting

Symptoms, their likely causes and what to do, collected from the pages of
this handbook. Most boards have not been tried with the current firmware
yet ([how far each board is tested](../reference/status.md)): if
something here does not match what your board does, that is worth an
[issue](https://github.com/element54/firmware-osc/issues).

## USB and flashing

### The serial port cannot be opened

On Linux, serial ports belong to the group `dialout` (`uucp` on Arch
Linux). Add your user (and the user a host service such as SlotPilot
runs as) to it, e.g. `sudo usermod -aG dialout $USER`, then log out and
in again. Check also that no other program has the port open: one
serial port takes one program at a time.

### No serial port shows up

- The cable carries power only: try one that carries data.
- **ESP32-C3, ESP32-S3:** OSRP and the serial port are on the chip's own
  USB port (USB Serial/JTAG). A board whose connector goes to a
  USB-to-UART bridge, or the bridge's connector on a board with two,
  shows a port, but OSC does not speak there. Use the chip's own port
  ([ESP32-C3 and ESP32-S3](../getting-started/esp32.md#1-what-you-need)).
- **Arduino Due:** OSRP is on the **native** USB port only; the
  programming port is for flashing ([Arduino
  Due](../getting-started/arduino-due.md#the-two-usb-ports)). The native
  port is gone while the Due restarts, and for good when the firmware
  was lost (below).
- **Pico 2, Pico 2 W:** a board held in BOOTSEL mode shows a drive, not a
  serial port: unplug it and plug it in without BOOTSEL.
- **Port opened at 1200 baud:** on the Due and the Pico that is the
  signal for the boot loader. The Pico restarts into it; the Due loses
  its firmware until it is flashed again. Open the port at any other
  baud rate.

### esptool cannot connect to an ESP32

Start the chip in its download mode by hand: hold the BOOT button while
the board starts (reset it or plug it in), let go, and run esptool again;
start the board once more after flashing ([ESP32-C3 and
ESP32-S3](../getting-started/esp32.md#3-flash-it)).

### After flashing, the board forgot its name, settings or configuration

- **ESP32:** `osc-<version>-<board>-full.bin` covers the whole flash and
  clears the settings, the name, the own operation's configuration and
  the Bluetooth bonds. To flash and keep them, use the release's
  `-parts.zip` with `write-flash @flash_args`.
- **Arduino Due:** bossac erases the whole flash. Let the host configure
  the Due again.
- **Pico 2, Pico 2 W:** flashing by UF2 file or update leaves the stored
  area alone; this should not happen.

## Wi-Fi and the network

### The setup access point does not appear

- A network is already set: the access point opens only while none is.
  Set another network from a host over USB (`wifi_ssid`,
  `wifi_password`, then a restart), or hold the board's button for 5
  seconds to forget it ([Wi-Fi setup](wifi.md)).
- The setting `radios` leaves Wi-Fi out: set it back from a host, or hold
  the button for 5 seconds.
- A connection over USB, Ethernet or Bluetooth LE is active: the
  controller switches Wi-Fi off, the access point with it, until 30
  seconds after no connection is active any more ([one host at a
  time](wifi.md#one-host-at-a-time)).
- **Waveshare board:** while it has an address over Ethernet, Wi-Fi is
  off: pull the cable ([Ethernet](ethernet.md)).
- The board has no Wi-Fi: the Pico 2 (also the Pico 2 firmware on a
  Pico 2 W) and the Arduino Due.

### The controller does not join the network

It keeps trying the network it was given (the Pico 2 W every 30 seconds,
and not while a Bluetooth host is connected), but never opens the access
point again by itself. A wrong name or password is set anew from a host
over USB, or by holding the button for 5 seconds and starting over at
the access point. A password is empty (an open network) or 8 to 63
characters.

### The setup page does not load

Open http://192.168.4.1/ while joined to the access point `OSC-…`: the
page is served only to devices that joined it, not over the network the
controller joined or over Ethernet.

### A host cannot reach the controller over Wi-Fi, Bluetooth LE or Ethernet

- Another connection is active and switched that radio off: over USB or
  Ethernet, Wi-Fi and Bluetooth LE are off; over Wi-Fi, Bluetooth LE;
  over Bluetooth LE, Wi-Fi. They come back 30 seconds after no connection
  is active any more (`BYE`, or the connection closed). A connection that
  broke without the controller noticing stays active; USB always works
  ([one host at a time](wifi.md#one-host-at-a-time)).
- Too many connections: the ESP32 keeps three TCP connections, the
  Pico 2 W two; one more closes the oldest one that is not active.
- Over Ethernet with no DHCP server, the controller takes a link-local
  address (169.254.x.x) after 6 seconds; a computer at the other end of
  the cable needs one in the same range.

## Bluetooth LE

### Pairing is refused

The controller lets a host pair only while no host is bonded, or for two
minutes after a press of the board's button (BOOT on the ESP32, BOOTSEL
on the Pico 2 W). Press it, then pair in the operating system
([Bluetooth LE](bluetooth.md#pairing)).

### The host no longer connects after the bonds were forgotten

Holding the button for 5 seconds forgets every bond. Remove the
controller from the host's Bluetooth devices too (e.g. `bluetoothctl
remove <address>`), or it keeps trying its old keys, and pair again
([Bluetooth LE](bluetooth.md#forgetting-the-bonds)).

### A host cannot get back in after its link broke

Two links can be connected; the controller makes room for a third by
disconnecting the oldest link that is not active, but a stranger who
connects again at once can win the free slot. USB always works
([Bluetooth LE](bluetooth.md)).

## The track and the outputs

### The track power came on by itself

That is the own operation: a controller a host configured once switches
the track power on at power-up, and the chaos buttons switch it off and
on ([own operation](own-operation.md)). A chaos button pressed at
power-up keeps it off. On ESP32 boards the reset (EN) button counts as
power-up too. Mark outputs that must not come on (lamps) as `chaos=0` in
the track's configuration.

### The track power stays off after a restart

After any start but power-up (`RESTART`, a firmware update, a crash, the
watchdog, a brownout), after `BYE` and after a host's configuration was
ended at the controller, the own operation starts with the power off.
Press a chaos button to switch it on.

### Nothing is driven at all

The controller was never configured, or its stored configuration was
erased (flashing the Due, or an ESP32 with the `-full.bin` file). Let a
host configure it once.

### A chaos button does not switch the power back on

While a host's configuration is in force, chaos buttons only switch the
outputs off; switching them on is the host's. Pressing the board's
button, or a chaos button, while no host is connected ends the host's
configuration, with the power off; the next press on a chaos button
switches it on.

### Waveshare board: the controller restarted on its own

When the relays cannot be switched for a second (the I/O expander does
not answer), the controller restarts once, which lets every relay go
([Waveshare ESP32-S3-ETH-8DI-8RO](../boards/waveshare-eth-8di-8ro.md)).
On ESP32 boards the watchdog also restarts the chip when the task that
runs OSRP hangs for 5 seconds ([inputs and
outputs](inputs-and-outputs.md#esp32-the-watchdog)).

## Firmware update

### `UPDATE BEGIN` answers `ERR busy`

- A host's configuration is in force: end it with `BYE` and greet the
  controller again.
- The running firmware is still on trial (`trial=1` in `HELLO`): keep a
  host connected until the controller sends `KEPT`
  ([keeping the new firmware](update.md#keeping-the-new-firmware)).

### `ERR unsupported`

The update goes over USB only, never over TCP or Bluetooth LE. Connect
the controller by its USB cable.

### `ERR update_failed` at `UPDATE APPLY`

The image is for another board (its image mark names another `board=`),
has no image mark, or is not the update image: send the release's
`osc-<version>-<board>-update.bin` (on the Due `-arduino-due-update.bin`)
of the same board ([the image mark](update.md#the-image-mark)).

### The host refuses the image

A host that knows only the firmware before the simplified OSRP refuses
the images of this firmware. Move such a controller by cable once (the
[getting started](../getting-started/choosing-a-board.md) page of its
board), and update over OSRP from then on.

### The old firmware is back after an update

A new firmware runs on trial until a host was active on it for 60
seconds and sent a line after that (`KEPT`). Any restart before that
(power, a crash, the watchdog, the button) starts the old firmware
again. Update again and keep the host connected for that minute
([keeping the new firmware](update.md#keeping-the-new-firmware)).

### No `update` among the capabilities

- **Pico 2, Pico 2 W:** the partition table is missing: copy
  `osc-<version>-<board>-install.uf2` to the BOOTSEL drive once.
- **Arduino Due:** only the build `due_update` offers it.
- **ESP32:** a controller flashed without its partition table has no
  second slot: flash the release's `-full.bin` or `-parts.zip`.

## Getting a Due back

The chip has no fallback of its own: it boots whatever bank GPNVM2 names.
An image that fails before it can count its starts leaves the Due
stuck in it, and so does an erased bank that GPNVM2 points at.

- **Programming port**: flash it again as on [Arduino
  Due](../getting-started/arduino-due.md#3-flash-it) (or, building it
  yourself, `pio run -e due_update -t upload`). Opening the port at 1200
  baud makes the 16U2 press the chip's ERASE: that erases both banks and
  clears GPNVM1 (perhaps every GPNVM bit, not confirmed); bossac
  (PlatformIO's `tool-bossac`, BOSSA 1.7) then writes bank 0 and sets
  GPNVM1. Whether ERASE also clears GPNVM2 is not proven yet. If the Due
  stays dark after flashing, GPNVM2 still names bank 1, which ERASE
  emptied, and no firmware runs to help. The dependable way out is an SWD
  debugger clearing the bit, e.g. OpenOCD's `at91sam3 gpnvm clr 2`.
  Without one, the update build's image would have to go into both banks
  in the same SAM-BA session, since every 1200-baud touch presses ERASE
  again and empties bank 0 too: the usual upload without its reset
  (`-R`), then, without a new touch, `bossac --port=<port> -U false
  --offset=0x40000 -w -v -b osc-<version>-arduino-due-update.bin -R` with
  a bossac that knows `--offset` (see `bossac --help`). Untried.
- **Native port at 1200 baud** (the Arduino core's way into SAM-BA): the
  update build clears GPNVM2 as well as GPNVM1 before resetting into
  SAM-BA, so bossac's image in bank 0 is the one booted. It looks for
  the request in its loop; should the Arduino core's own reset come first
  (250 ms later), GPNVM2 stays as it was: then as above.
