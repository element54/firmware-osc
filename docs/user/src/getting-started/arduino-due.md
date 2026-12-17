# Arduino Due

PlatformIO firmware on the Arduino core: pin edges stamped in the
interrupt, the native USB port, storage in flash, the [own
operation](../using/own-operation.md) without a host, and in the
build `due_update` [firmware update over OSRP](../using/update.md)
through the second flash bank. No Wi-Fi or Bluetooth.

## The two USB ports

The Due has two USB ports, and each has a job:

- **Programming port** (next to the power jack): only for flashing, with
  `bossac` through `pio run -t upload`. Opening it resets the Due, so it
  carries no OSRP.
- **Native USB port**: OSRP. Opening it does not reset the board, so a host
  that lost the connection for a moment carries on where it was. The
  firmware itself provides the port, so it is gone while the Due
  restarts. Point SlotPilot's `osrp_serial` at this port.

Flashing erases the whole flash, and with it the name and the own
operation's configuration stored there: the Due drives nothing until a
host configures it again. This is also how a Due with firmware from
before the simplified OSRP moves to this one.

## The USB connection

The native USB port is one serial connection, open while the host has the
port set up; it becomes active with a valid `HELLO`. Closing the port, or
pulling the cable, changes nothing: a host's configuration stays in
force and the outputs as they are until the host comes back, says `BYE`,
a chaos input switches them off, or the Due restarts. The Due has no
button, so the own operation comes back only with `BYE` or a restart.

Keep the port at any baud rate but 1200: the Arduino core restarts the
Due into its ROM bootloader when the port is set to 1200 baud with DTR
low, and the firmware is gone until it is flashed again.

What the Due offers: `io`, the name kept in flash, an event buffer of 64
events, no settings; the build `due_update` adds `update` (below). The
`boot` in `HELLO` comes from the chip's true random number generator. A
hardware watchdog restarts the Due if its loop stops for a second. Flash
writes run with interrupts off, so input edges meanwhile are missed: the
Due reads its inputs again after each write.
