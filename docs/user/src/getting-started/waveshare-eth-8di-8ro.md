# Waveshare ESP32-S3-ETH-8DI-8RO

This page takes the Waveshare ESP32-S3-ETH-8DI-8RO from the box to a
connected host: a controller with nothing to solder but the wires to the
track.

The board, and its PoE version ESP32-S3-POE-ETH-8DI-8RO with the same
pins, is an ESP32-S3 board with eight digital inputs, eight relays and
Ethernet on board. It runs the ESP32 firmware
([ESP32-C3 and ESP32-S3](esp32.md)) in a build of its own, which reports
`board=esp32-s3-8di-8ro`.

> **Note:** Tested so far: this board is the one OSC was tried on, with
> SlotPilot and the protocol before its simplification: USB, Wi-Fi with
> the setup access point, mDNS, TCP, the inputs and relays, Bluetooth LE
> pairing, a firmware update with its rollback and a short race. Its
> Ethernet builds but has not been tried on a board yet. See [how far
> each board is tested](../reference/status.md).

## 1. What you need

- **The board**, ESP32-S3-ETH-8DI-8RO or ESP32-S3-POE-ETH-8DI-8RO, and
  its power supply as Waveshare's documentation for the board says.
- **A USB cable** that carries data, for flashing and for a host over
  USB.
- **A network cable** if the controller is to be on your network by
  Ethernet (or a host's computer straight at the other end).
- **A computer** with Python, for esptool (step 3), and later the host
  software, such as [SlotPilot](https://github.com/element54/slotpilot).
- **Sensors and buttons** for the inputs DI1–DI8. The inputs read `L`
  when energised, so wire them active low.
- **The track power, lamps and so on**, wired through the relays 1–8.
  The relays are outputs only.

Pins and numbers: [Waveshare ESP32-S3-ETH-8DI-8RO](../boards/waveshare-eth-8di-8ro.md).

## 2. Get the release file

Download the files for this board from the
[latest release](https://github.com/element54/firmware-osc/releases)
([release files](../reference/release-files.md)):

| File | What for |
| --- | --- |
| `osc-<version>-esp32-s3-8di-8ro-full.bin` | The first installation by cable. |
| `osc-<version>-esp32-s3-8di-8ro-parts.zip` | Flashing by cable again later, keeping what the board stored. |
| `osc-<version>-esp32-s3-8di-8ro-update.bin` | Updates over USB from a host. |

> **Note:** The files of the plain ESP32-S3 (`esp32s3`) do not fit: they
> know neither the relays nor Ethernet, and an update for another board
> is refused.

## 3. Flash it

1. Install esptool: `pip install esptool`.
2. Plug the board in by USB. On Linux it shows up as `/dev/ttyACM0` (or
   the next number), on Windows as a `COM` port.
3. Write the `-full.bin` file:

   ```sh
   esptool --chip esp32s3 --port /dev/ttyACM0 write-flash 0x0 osc-<version>-esp32-s3-8di-8ro-full.bin
   ```

> **Note:** On Linux your user needs the group `dialout` (`uucp` on Arch
> Linux; see
> [troubleshooting](../using/troubleshooting.md#the-serial-port-cannot-be-opened)).

This writes the whole firmware from offset 0 and clears what the board
stored (settings, name, the own operation's configuration, Bluetooth
bonds). To flash again later and keep them, unpack the `-parts.zip` and,
in its folder, run:

```sh
esptool --chip esp32s3 --port /dev/ttyACM0 write-flash @flash_args
```

If esptool cannot connect, start the chip in its download mode:

1. Hold the BOOT button while the board starts (switch it on, or reset
   it).
2. Let go and run the command again.
3. Start the board once more after flashing.

Later updates go over USB from a host ([firmware update](../using/update.md)).

## 4. First connection

- **USB**: the board's USB port is one OSRP connection. Point the host at
  the serial port from step 3.
- **Ethernet**: plug in the cable.
  - The controller takes its address by DHCP, or, with no DHCP server
    within 6 seconds (a cable straight to a computer), a link-local one
    (169.254.x.x).
  - It is then `osrp-<uid>.local` (the uid, the chip's MAC address, in
    lower case) on TCP port 7350, announced by mDNS.
  - A fixed address is set with the settings `eth_address`,
    `eth_netmask` and `eth_gateway` ([Ethernet](../using/ethernet.md)).
- **Wi-Fi**: while the controller has no address over the cable, it opens
  its setup access point `OSC-` and the last four digits of its uid. Join
  it and open http://192.168.4.1/ to set your network, or set
  `wifi_ssid` and `wifi_password` from a host over USB
  ([Wi-Fi setup](../using/wifi.md)). While the controller has an address
  over Ethernet, Wi-Fi and the access point are off.
- **Bluetooth LE**: it advertises as `OSRP <name>` (`OSRP <uid>` without
  a name). The first host pairs freely, a later one after a press on
  BOOT ([Bluetooth LE](../using/bluetooth.md)).

### The BOOT button

The BOOT button (GPIO 0) is the board's button for OSC
([the board's button](../using/button-and-settings.md)):

- **A press** opens Bluetooth pairing for two minutes and ends a host's
  configuration while no host is connected.
- **Held for 5 seconds** it sets the radio settings (both radios on, no
  Wi-Fi network) and the Ethernet settings (DHCP) back to their
  defaults, forgets the Bluetooth bonds and restarts.

## 5. Connect a host

[SlotPilot](https://github.com/element54/slotpilot) talks to the
controller as an OSRP device:

- **OSRP (network)** over Ethernet or Wi-Fi (found by its uid);
- **OSRP (serial)** over USB;
- **OSRP (Bluetooth LE)**.

Its handbook shows each step: [OSRP
devices](https://element54.github.io/slotpilot/latest/operations/hardware/osrp.html).
The inputs are named `DI1`–`DI8` and the relays `RELAY1`–`RELAY8`, so a
track profile can use the names.

Once configured, the controller also runs the track without a computer:
the relays that carry track power come on at power-up, and the chaos
buttons switch them off and on ([own operation](../using/own-operation.md)).

> **Warning:** The relays let go (off) at every restart the firmware
> makes; wire the track so that this is safe.

## Next

- [Inputs, outputs and chaos buttons](../using/inputs-and-outputs.md)
- [Ethernet](../using/ethernet.md)
- [Firmware update and rollback](../using/update.md)
- [Troubleshooting](../using/troubleshooting.md)
