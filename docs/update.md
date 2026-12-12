# Firmware update over OSRP

A host such as SlotPilot updates a controller's firmware over its OSRP link
(OSRP section 8, capability `update`): the image goes over USB, TCP or
Bluetooth LE in blocks, the controller writes it beside the firmware it
runs, checks it and starts it only then. Each port says below what it
writes where and what happens when a new firmware does not start.

## The key

An update needs a proof (OSRP section 7.1): an HMAC with a 32-byte key
the controller and the host share. The host sets the key once **over
USB** (`KEY set`); TCP and Bluetooth LE refuse it. Without a key, a
controller answers every update with `auth_required`. A forgotten key is
cleared at the controller itself (the port's README says how); clearing
it leaves the firmware as it is.

## What the host sends

```
AUTH hmac                                         → OK nonce=…
UPDATE BEGIN size=<bytes> sha256=<hex> proof=…    → OK chunk=<bytes>
UPDATE DATA <offset> <Base64 of chunk bytes>      → OK   (every block)
UPDATE END                                        → OK   (every byte there, SHA-256 right)
UPDATE APPLY                                      → OK   (then the restart)
```

`END` and `APPLY` read the whole image back and take a few seconds on a
large one. After `APPLY` the controller enters the safe state, lets go of
its outputs and restarts into the new firmware, which reports its new `fw`
in `HELLO`. A host must not update a controller during a race.

## ESP32-C3 and ESP32-S3

The image is `build/osc.bin` of an ESP-IDF build of this firmware for the
same chip and board.

**Two app slots.** The flash holds two app slots (`ota_0`, `ota_1`, 1984 KB
each, `partitions.csv`) and `otadata`, which says which one starts. An
update goes to the slot the firmware does not run from, in blocks of 160
bytes; each 4 KB flash sector is erased when the first block reaches it.
`APPLY` refuses (`update_failed`, the old firmware stays) an image for
another chip, an image that is no OSC firmware and one for another board
(each image carries its board name, e.g. `esp32c3` or
`waveshare-esp32-s3-eth-8di-8ro`), then ESP-IDF checks the image itself
(segments, checksum, SHA-256, chip revision).

**Rollback.** A new firmware starts on trial. It keeps itself once a host
has made a connection active with a valid `HELLO` (USB, TCP or Bluetooth
LE): then a host has reached it, which is what the controller is for.
Until then every reset (power off and on, a crash, the button, the setup
page) starts the old firmware again. So a firmware that no host can talk
to is gone after one power cycle. The next host after a rollback gets a
log line naming the firmware that did not start. Settings, key, bonds,
configuration and name live in NVS, not in the slots: the old firmware
finds them as the new one left them.

**Once by cable.** Firmware from before updates (no `update` in `CAP`)
has a single app partition. The first firmware with
updates has to be flashed once by cable, with its bootloader, partition
table and `otadata`, as `idf.py flash` does:

```sh
idf.py -p /dev/ttyACM0 flash
```

or, in the folder of the files of a CI build (`flash_args`, `osc.bin`,
`ota_data_initial.bin`, `bootloader/`, `partition_table/`):

```sh
python -m esptool --chip esp32c3 write-flash @flash_args   # or esp32s3
```

Do not erase the flash (`erase-flash`): the NVS partition keeps its offset
and size, so the settings, the key and the Bluetooth bonds stay. The app
starts in `ota_0`, where the old one was. A controller whose partition
table was not flashed has no second slot and offers no `update`.
