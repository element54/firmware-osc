# ESP32-C3 and ESP32-S3

This page takes a plain ESP32-C3 or ESP32-S3 board from the box to a
connected host. The Waveshare ESP32-S3-ETH-8DI-8RO, with its inputs,
relays and Ethernet, has [a page of its own](waveshare-eth-8di-8ro.md).

> **Note:** Tested so far: the ESP32-S3 firmware was tried on the
> Waveshare board with the protocol before its simplification; the
> ESP32-C3 builds but has not been tried on a board yet. See [how far
> each board is tested](../reference/status.md).

## The firmware

The ESP-IDF firmware offers:

- GPIO edges stamped in the interrupt (in IRAM, so flash writes hold up
  no edge);
- USB Serial/JTAG;
- [Wi-Fi](../using/wifi.md) with a setup access point, TCP on port 7350
  and mDNS;
- [Bluetooth LE](../using/bluetooth.md);
- storage in NVS;
- OSRP settings for the radios, which are switched off while a
  connection over another transport is active;
- Ethernet on boards that have it ([Ethernet](../using/ethernet.md));
- [firmware update](../using/update.md) over OSRP with rollback;
- the [own operation](../using/own-operation.md) without a host.

## 1. What you need

- **A board with an ESP32-C3 or ESP32-S3** and at least 4 MB of flash.
  The firmware's two app slots fill 4 MB; more flash stays unused.
- **A USB connector wired to the chip's own USB port** (USB Serial/JTAG,
  GPIO 18 and 19 on the C3, 19 and 20 on the S3): OSRP over USB runs on
  it.
  - A board that has only a USB-to-UART bridge can be flashed, but then
    speaks OSRP over Wi-Fi and Bluetooth LE only.
  - Boards with two USB connectors (such as the ESP32-S3-DevKitC-1) have
    one for the chip's own port and one for the bridge: use the chip's.
- **A USB cable** that carries data, not only power.
- **A computer** with Python, for esptool (step 3), and later the host
  software, such as [SlotPilot](https://github.com/element54/slotpilot).
- **Sensors and buttons** for the inputs (lane sensors, chaos buttons).
- **Relay modules or drivers** for the outputs (track power, lamps): a
  GPIO drives no relay coil by itself.

Which pins you can use, and which to avoid, is on the pin page of the
[ESP32-C3](../boards/esp32-c3.md) and the [ESP32-S3](../boards/esp32-s3.md).

## 2. Get the release file

Download the file for your chip from the
[latest release](https://github.com/element54/firmware-osc/releases)
([release files](../reference/release-files.md)):

| Chip | First installation | Kept for later updates |
| --- | --- | --- |
| ESP32-C3 | `osc-<version>-esp32c3-full.bin` | `osc-<version>-esp32c3-update.bin` |
| ESP32-S3 | `osc-<version>-esp32s3-full.bin` | `osc-<version>-esp32s3-update.bin` |

`SHA256SUMS` in the same release lets you check the download, e.g.
`sha256sum --check --ignore-missing SHA256SUMS` in the download folder.

## 3. Flash it

1. Install esptool: `pip install esptool`.
2. Plug the board in by its chip's own USB port. On Linux it shows up as
   `/dev/ttyACM0` (or the next number), on Windows as a `COM` port.
3. Write the `-full.bin` file:

   ```sh
   esptool --chip esp32c3 --port /dev/ttyACM0 write-flash 0x0 osc-<version>-esp32c3-full.bin
   ```

   For an ESP32-S3, take `--chip esp32s3` and the `esp32s3` file. If the
   command `esptool` is not found, use `python -m esptool`.

> **Note:** On Linux your user needs the group `dialout` (`uucp` on Arch
> Linux) to open the port (see
> [troubleshooting](../using/troubleshooting.md#the-serial-port-cannot-be-opened)).

The `-full.bin` file is the whole flash from offset 0: the bootloader,
the partition table, the firmware and an erased NVS. It clears what the
board stored (the settings, the name, the own operation's configuration
and the Bluetooth bonds), which is what a new board wants.

### Flashing again and keeping what the board stored

To flash again later **without** losing what the board stored (for
example to move a board from firmware of the protocol before the
simplification), take `osc-<version>-<board>-parts.zip` instead, unpack
it and, in its folder, run:

```sh
esptool --chip esp32c3 --port /dev/ttyACM0 write-flash @flash_args   # or esp32s3
```

### If esptool cannot connect

Put the chip into its download mode by hand:

1. Hold the BOOT button.
2. Press and release the reset (EN) button.
3. Release BOOT and run the command again.
4. Press reset once more after flashing to start the firmware.

After this first installation by cable, a host updates the firmware over
USB with the `-update.bin` file ([firmware update](../using/update.md)).

## 4. First connection over USB

The chip's own USB port is now one OSRP connection, nothing else: the
firmware has no console, and its log lines go as plain text to the
active connection. Point the host at the serial port from step 3.

> **Note:** On Linux, `/dev/serial/by-id/…` keeps its name when you plug
> boards in again.

## 5. Wi-Fi

A new board has no network set, so it opens an open access point of its
own: `OSC-` and the last four digits of its uid (the uid is the chip's
MAC address, 12 hex digits, as `HELLO` reports it). Set your network in
one of two ways:

- **Setup page**: join that access point with a phone or computer, open
  http://192.168.4.1/ and enter your network's name and password.
- **From a host over USB**: set the settings `wifi_ssid` and
  `wifi_password` (in SlotPilot: the device's **Settings** tab on its
  OSRP devices page) and restart the controller.

The controller restarts, joins the network and is then
`osrp-<uid>.local` (the uid in lower case) on TCP port 7350, announced
by mDNS.

Once a network is set, the access point does not open again by itself.
Holding the BOOT button for 5 seconds sets the radio settings back to
their defaults (both radios on, no Wi-Fi network), forgets the Bluetooth
bonds and restarts, so the access point opens again. Details: [Wi-Fi setup](../using/wifi.md).

## 6. Bluetooth LE

- The controller advertises as `OSRP <name>` (or `OSRP <uid>` while it
  has no name).
- The first host pairs without more ado.
- For a second host, or after a host lost its bond, press the BOOT
  button once: pairing is then open for two minutes.
- Pair in the operating system, not in the host software.

Details: [Bluetooth LE](../using/bluetooth.md).

## 7. Connect a host

[SlotPilot](https://github.com/element54/slotpilot) talks to the
controller as an OSRP device:

- **OSRP (serial)** over USB;
- **OSRP (network)** over Wi-Fi (found by its uid);
- **OSRP (Bluetooth LE)**.

Its handbook shows each step: [OSRP
devices](https://element54.github.io/slotpilot/latest/operations/hardware/osrp.html).
Only one host connection is active at a time, and while one is active
the radios it does not use are off ([connecting a
host](../using/connecting-a-host.md)).

Once SlotPilot has configured the controller, it also runs the track
without a computer: track power on at power-up, the chaos buttons switch
it off and on ([own operation](../using/own-operation.md)).

> **Warning:** Wire it so that this is safe before you switch it on with
> the track connected.

## Next

- [Inputs, outputs and chaos buttons](../using/inputs-and-outputs.md)
- [The board's button and settings](../using/button-and-settings.md)
- [Firmware update and rollback](../using/update.md)
- [Troubleshooting](../using/troubleshooting.md)
