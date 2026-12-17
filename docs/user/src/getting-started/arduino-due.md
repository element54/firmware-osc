# Arduino Due

This page takes an Arduino Due from the box to a connected host.

> **Note:** Tested so far: the firmware builds, but has not been tried on
> a board yet; the build `due_update` least of all. See [how far each
> board is tested](../reference/status.md).

## The firmware

The PlatformIO firmware on the Arduino core offers:

- pin edges stamped in the interrupt;
- the native USB port;
- storage in flash;
- the [own operation](../using/own-operation.md) without a host;
- in the build `due_update`, [firmware update over OSRP](../using/update.md)
  through the second flash bank.

No Wi-Fi or Bluetooth.

## 1. What you need

- **An Arduino Due** (SAM3X8E).
- **USB cables** for both of its USB ports (below): one to flash, one
  for the host.
- **A computer** with bossac (step 3), and later the host software, such
  as [SlotPilot](https://github.com/element54/slotpilot).
- **Sensors and buttons** for the inputs.
- **Relay modules or drivers** made for 3.3 V logic for the outputs.

> **Warning:** The Due runs at 3.3 V and its pins are **not 5 V
> tolerant**: [pins](../boards/arduino-due.md).

## The two USB ports

The Due has two USB ports, and each has a job:

| Port | Job |
| --- | --- |
| **Programming port** (next to the power jack) | Only for flashing, with bossac. Opening it resets the Due, so it carries no OSRP. |
| **Native USB port** | OSRP. Point the host at this port. Opening it does not reset the board, so a host that lost the connection for a moment carries on where it was. The firmware itself provides the port, so it is gone while the Due restarts. |

## 2. Get the release file

Download one of the Due's files from the
[latest release](https://github.com/element54/firmware-osc/releases)
([release files](../reference/release-files.md)):

| File | What |
| --- | --- |
| `osc-<version>-arduino-due.bin` | The default build `due`. No firmware update over OSRP: every new version goes by bossac. Take this one for a track. |
| `osc-<version>-arduino-due-update.bin` | The build `due_update`, with [firmware update over OSRP](../using/update.md#arduino-due). Not yet tried on a board; read [the build `due_update`](../using/update.md#the-build-due_update) and [getting a Due back](../using/troubleshooting.md#getting-a-due-back) first. |

## 3. Flash it

Flashing goes through the **programming port** with bossac, from
[BOSSA](https://github.com/shumatech/BOSSA) or the copy that comes with
the Arduino IDE's support for the Due. It takes two steps:

1. Opening the port at 1200 baud makes the board erase the chip and wait
   in its ROM bootloader.
2. bossac writes the image into the first flash bank and sets the chip
   to boot from flash.

On Linux, with the programming port at `/dev/ttyACM0`:

```sh
stty -F /dev/ttyACM0 1200
bossac --port=ttyACM0 -U false -e -w -v -b osc-<version>-arduino-due.bin -R
```

These are the steps PlatformIO takes when it uploads to a Due. On other
systems use their port name (e.g. `COM3`) and a terminal program or the
Arduino IDE for the 1200-baud touch.

> **Note:** Your user needs the group `dialout` (`uucp` on Arch Linux) on
> Linux to open the port (see
> [troubleshooting](../using/troubleshooting.md#the-serial-port-cannot-be-opened)).

Flashing erases the whole flash, and with it the name and the own
operation's configuration stored there: the Due drives nothing until a
host configures it again. This is also how a Due with firmware from
before the simplified OSRP moves to this one.

## 4. First connection over USB

Plug the **native USB port** into the computer that runs the host.

- It is one serial connection, open while the host has the port set up;
  it becomes active with a valid `HELLO`.
- Closing the port, or pulling the cable, changes nothing: a host's
  configuration stays in force and the outputs as they are until the
  host comes back, says `BYE`, a chaos input switches them off, or the
  Due restarts.
- The Due has no button, so the own operation comes back only with `BYE`
  or a restart.

> **Warning:** Keep the port at any baud rate but 1200: the Arduino core
> restarts the Due into its ROM bootloader when the port is set to 1200
> baud with DTR low, and the firmware is gone until it is flashed again.

### What the Due offers

- `io`, the name kept in flash, an event buffer of 64 events, no
  settings; the build `due_update` adds `update`
  ([firmware update](../using/update.md#arduino-due)).
- The `boot` in `HELLO` comes from the chip's true random number
  generator.
- A hardware watchdog restarts the Due if its loop stops for a second.
- Flash writes run with interrupts off, so input edges meanwhile are
  missed: the Due reads its inputs again after each write.

## 5. Connect a host

[SlotPilot](https://github.com/element54/slotpilot) talks to the Due as
an **OSRP (serial)** device on the native USB port. Its handbook shows
each step: [OSRP
devices](https://element54.github.io/slotpilot/latest/operations/hardware/osrp.html).
The pins are named as the Arduino names them, `D2`–`D53` and `A0`–`A11`.

Once configured, the Due also runs the track without a computer: track
power on at power-up, the chaos buttons switch it off and on
([own operation](../using/own-operation.md)).

> **Warning:** Wire it so that this is safe before you switch it on with
> the track connected.

## Next

- [Inputs, outputs and chaos buttons](../using/inputs-and-outputs.md)
- [Firmware update and rollback](../using/update.md#arduino-due)
- [Troubleshooting](../using/troubleshooting.md)
