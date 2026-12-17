# Raspberry Pi Pico 2 and Pico 2 W

This page takes a Raspberry Pi Pico 2 or Pico 2 W from the box to a
connected host.

> **Note:** Tested so far: the firmware for both boards builds, but has
> not been tried on a board yet. See [how far each board is
> tested](../reference/status.md).

## The firmware

The PlatformIO firmware on the Arduino-Pico core offers:

- pin edges stamped in the interrupt;
- USB;
- storage in flash;
- [firmware update over OSRP](../using/update.md) with two partitions;
- the [own operation](../using/own-operation.md) without a host;
- on the Pico 2 W also [Wi-Fi](../using/wifi.md) with a setup access
  point, TCP on port 7350, mDNS and [Bluetooth LE](../using/bluetooth.md).

## 1. What you need

- **A Raspberry Pi Pico 2** (USB only) or **Pico 2 W** (USB, Wi-Fi and
  Bluetooth LE). Both have the RP2350 chip; the original Pico and Pico W
  (RP2040) are not supported.
- **A USB cable** that carries data, not only power.
- **A computer** for copying a file to the board, and later the host
  software, such as [SlotPilot](https://github.com/element54/slotpilot).
- **Sensors and buttons** for the inputs.
- **Relay modules or drivers** made for 3.3 V logic for the outputs.

The pins run at 3.3 V, have pull-ups but no usable pull-downs, and drive
a few milliamps only: [pins](../boards/pico2.md).

## 2. Get the release files

Download the files for your board from the
[latest release](https://github.com/element54/firmware-osc/releases)
([release files](../reference/release-files.md)): `pico2` for a Pico 2,
`pico2w` for a Pico 2 W.

| File | What for |
| --- | --- |
| `osc-<version>-<board>-install.uf2` | Once per board: the partition table and the firmware. |
| `osc-<version>-<board>.uf2` | Flashing by hand later, to the BOOTSEL drive. |
| `osc-<version>-<board>-update.bin` | Updates over USB from a host. Not for flashing by hand. |

> **Note:** The Pico 2 firmware also runs on a Pico 2 W, without Wi-Fi;
> an update takes only an image for the board the running firmware was
> built for.

## 3. Flash it

The flash holds two partitions, A and B, for two firmware images. The
area for what survives a restart (the name, the own operation's
configuration, the settings and the Bluetooth bonds) lies outside both.

### First installation: `install.uf2` once

On a board with no partition table yet:

1. Hold the BOOTSEL button while plugging the board in.
2. Copy `osc-<version>-<board>-install.uf2` to the drive that appears.

It writes the partition table and the firmware into partition A, and
leaves the stored configuration, name, settings and Bluetooth bonds
alone. This is also how a board with firmware from before the simplified
OSRP moves to this one.

> **Note:** Without the table the firmware still runs, but offers no
> update.

### Later updates

- **From a host**: over USB with the `-update.bin` file
  ([firmware update](../using/update.md)).
- **By hand**: copy `osc-<version>-<board>.uf2` to the BOOTSEL drive.

Flashing by hand works like this:

- The boot ROM asks where the image goes: on a board with the table, the
  partition that would not start now (the other one of A and B); then a
  flash update boot starts it.
- Flashed by hand, the firmware is not on trial: it is kept at once, and
  the copy before it is gone from then on (the boot ROM erases its first
  sector when the new one is in B; one in A starts before an equal one in
  B).
- On a board without the table, the file writes the firmware to the
  start of flash.

## 4. First connection over USB

OSRP runs on the USB port (a CDC serial port; the baud rate is ignored).
On Linux it shows up as `/dev/ttyACM0` (or the next number;
`/dev/serial/by-id/…` keeps its name), on Windows as a `COM` port.

> **Note:** On Linux your user needs the group `dialout` (`uucp` on Arch
> Linux; see
> [troubleshooting](../using/troubleshooting.md#the-serial-port-cannot-be-opened)).

> **Warning:** Do not open it at 1200 baud: that is the signal to restart
> into the bootloader for an upload.

### The BOOTSEL button

The BOOTSEL button is the board's button for OSC while the firmware runs
([the board's button](../using/button-and-settings.md#raspberry-pi-pico-2-and-pico-2-w)):

- **A press** is an action at the controller (it ends a host's
  configuration while no host is connected); on the Pico 2 W it also
  opens Bluetooth pairing for two minutes.
- **Held for 5 seconds** on the Pico 2 W it sets the radio settings back
  to their defaults (both radios on, no Wi-Fi network), forgets the
  Bluetooth bonds and restarts.

## 5. Wi-Fi and Bluetooth LE (Pico 2 W)

### Wi-Fi

A new Pico 2 W has no network set, so it opens an open access point of
its own: `OSC-` and the last four digits of its uid (the chip's unique
id, 16 hex digits, as `HELLO` reports it). Set your network in one of two
ways:

- **Setup page**: join the access point, open http://192.168.4.1/ and
  enter your network's name and password.
- **From a host over USB**: set `wifi_ssid` and `wifi_password` and
  restart the controller.

It then joins the network (a join can take up to 20 seconds) and is
`osrp-<uid>.local` (the uid in lower case) on TCP port 7350, announced
by mDNS ([Wi-Fi setup](../using/wifi.md)).

### Bluetooth LE

- It advertises as `OSRP <name>` (`OSRP <uid>` without a name).
- The first host pairs freely, a later one after a press on BOOTSEL.

> **Warning:** The Pico 2 W pairs with LE legacy pairing: pair where
> nobody listens ([Bluetooth LE](../using/bluetooth.md)).

## 6. Connect a host

[SlotPilot](https://github.com/element54/slotpilot) talks to the
controller as an OSRP device:

- **OSRP (serial)** over USB;
- on the Pico 2 W also **OSRP (network)** over Wi-Fi (found by its uid)
  or **OSRP (Bluetooth LE)**.

Its handbook shows each step: [OSRP
devices](https://element54.github.io/slotpilot/latest/operations/hardware/osrp.html).
The pins are named as printed on the board, `GP1`–`GP22` and
`GP26`–`GP28`.

Once configured, the controller also runs the track without a computer:
track power on at power-up, the chaos buttons switch it off and on
([own operation](../using/own-operation.md)).

> **Warning:** Wire it so that this is safe before you switch it on with
> the track connected.

## Next

- [Inputs, outputs and chaos buttons](../using/inputs-and-outputs.md)
- [Connecting a host](../using/connecting-a-host.md)
- [Firmware update and rollback](../using/update.md)
- [Troubleshooting](../using/troubleshooting.md)
