# Firmware update

Firmware update over OSRP: what the core does, the rule that keeps a firmware on trial, and the image mark. The user's view is in the handbook: [Firmware update and rollback](../user/src/using/update.md).

Each port's updater is described with the port:

- [ESP32](port-esp32.md#firmware-update)
- [Raspberry Pi Pico 2](port-pico2.md#firmware-update)
- [Arduino Due](port-arduino-due.md#firmware-update-the-build-due_update)

## Update over OSRP

- Firmware update over OSRP goes over serial links only (a cable at the device), with no keys or proofs.
- The core speaks it (`UPDATE`, behind `Features::updater`; [core.md](core.md#features-and-settings)).
- The ESP32 port, the Pico 2, the Pico 2 W and the Arduino Due's build `due_update` offer `update` ([`docs/user/src/using/update.md`](../user/src/using/update.md)).
- Moving a board from firmware of the protocol before the simplification goes by cable only: the image mark's `\x03` makes hosts of the protocol before refuse the image ([below](#the-image-mark)).

## Keeping a firmware on trial

`KeepRule` (`keep.hpp`) is section 8's rule, which the device applies itself.

- **When it keeps:** at the first valid C or A line 60 s or more after the `HELLO` that made its connection active, on that connection, still active.
- **What restarts the count:** `BYE`, the connection's end and a takeover do; another `HELLO` on it does not.
- **Keeping:** the device calls `Updater::keep()` and buffers `KEPT` before carrying the line out.
- **A failed keep:** a `keep` that returns `false` (still on trial) sends no `KEPT`, logs once and is not tried again until the next start.

Related:

- `Device::keep_firmware(now)` is a port's own sooner rule (only after a valid `HELLO`). No port uses it; it is kept for such a rule and for the vectors' `@keep`, which `session_test` plays with it.
- `Updater::on_trial` (each port's own trial state, false once kept) gives `trial=1|0` in `HELLO` (last) for devices with `update`.
- `sha256.hpp` has SHA-256.

## The image mark

`image_mark.hpp` has the image mark every ESP32, Pico and Due image carries once ([`docs/user/src/using/update.md`](../user/src/using/update.md)):

| Part | Value |
| --- | --- |
| Size | 48 bytes, word-aligned |
| Magic | `\x7fOSC image mark\x03`, raised from `\x02` so that hosts of the protocol before refuse the images |
| Board | as in `board=`, zero-padded to 16 bytes |
| Version | as in `fw=`, zero-padded to 16 bytes |

- `image_mark(board, version)` builds it at compile time.
- `check_image_mark` (`ImageMarkSearch`) finds it in an image piece by piece, for the updaters' `activate`. The result is `MarkCheck::Ok` when found once, for the same board; else `Missing`, `OtherBoard`, `Twice` or `Unreadable`.
- It compares with a copy of the port's mark taken through a volatile pointer, so the magic never lands in the code a second time.
