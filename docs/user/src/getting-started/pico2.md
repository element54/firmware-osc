# Raspberry Pi Pico 2 and Pico 2 W

PlatformIO firmware on the Arduino-Pico core: pin edges stamped in the
interrupt, USB, storage in flash, [firmware update over
OSRP](../using/update.md) with two partitions, and the [own
operation](../using/own-operation.md) without a host; on the Pico 2 W
also [Wi-Fi](../using/wifi.md) with a setup access point, TCP on port
7350, mDNS and [Bluetooth LE](../using/bluetooth.md).

## Flashing

The flash holds two partitions, A and B, for two firmware images, and the
area for what survives a restart outside both (below). The first
installation on a board (no partition table yet) is **`install.uf2`
once**: hold the BOOTSEL button while plugging the board in, and copy
`install.uf2` to the drive that appears. It writes the partition table
and the firmware into partition A, and leaves the stored configuration,
name, settings and Bluetooth bonds alone. This is also how a board with
firmware from before the simplified OSRP moves to this one. Without the table the firmware still
runs, but offers no update.

After that, update over OSRP (below), or flash by hand: `pio run -t
upload` (works while OSC runs: PlatformIO restarts the board into its
boot loader through the USB port, then `picotool load -x` writes
`firmware.bin`), or copy `firmware.uf2` to the BOOTSEL drive. Both ask the
boot ROM where the image goes: on a board with the table, the partition
that would not start now (the other one of A and B); then a flash update
boot starts it. Flashed by hand, the firmware is not on trial: it is kept
at once, and the copy before it is gone from then on (the boot ROM erases
its first sector when the new one is in B; one in A starts before an
equal one in B). On a board without the table, both write the firmware to
the start of flash as before.

The Pico 2 firmware also runs on a Pico 2 W, without Wi-Fi; an update
takes only an image for the board the running firmware was built for.

## The USB connection

OSRP runs on the USB port (a CDC serial port; the baud rate is ignored).
Do not open it at 1200 baud: that is the signal to restart into the boot
loader for an upload.
