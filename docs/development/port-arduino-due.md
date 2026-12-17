# The Arduino Due port

The PlatformIO firmware for the Arduino Due in `ports/arduino/due/`. Building and flashing it: [building.md](building.md#arduino-due). The parts shared with other ports are in [core.md](core.md) and [update.md](update.md).

## The loop and the inputs

`ports/arduino/due/` is the Arduino Due firmware (PlatformIO, `platformio.ini`; C++17 instead of the core's default C++11, so `Arduino.h` comes after the standard headers and `min`/`max` are undefined). The Arduino loop owns the `osc::Device` (`main.cpp`); every input pin has an interrupt handler of its own (`board.cpp`, one template instance per pin) that stamps the edge with `micros()` into an `osc::Ring`, widened to 64 bits in the loop by `osc::WideClock` (a stamp a little after the loop's reading counts as now).

## Pins

Pins are numbered and named as the Arduino does (D2–D53, A0–A11 as 54–65; no D0/D1, DAC or CAN pins).

## USB

OSRP runs on the native USB port only: the host keeps DTR low, so `SerialUSB` would send nothing, and `usb_link.cpp` writes to the CDC endpoint itself, dropping what the host does not take within 5 ms.

The USB link is the core's one `Serial` connection, opened while the host has the port configured (`USBDevice.configured()`; a bus reset closes it, an unplugged Due on its own power does not notice); its end changes nothing.

## Start, restart and features

`boot` comes from the SAM3X's TRNG; `begin` gets `Start::PowerUp` only for RSTC_SR.RSTTYP 0 (general reset); the Due has no button for `act`. `take_request()` (`Restart`, `Apply`) waits up to 50 ms for the host to take the response, detaches USB and resets the chip. Features: a buffer of `kMinBuffer` (64) events (event texts are on the heap of 96 KB RAM), `flash_misses_edges`; no settings. The hardware watchdog is on (1 s, `watchdogSetup`).

## Storage

The uid is the chip's unique identifier and what survives a restart lives in the last 32 pages of the second flash bank (`flash_storage.cpp`, only the page access under `osc::PagedStorage`, through the ROM's IAP with interrupts off; regions `name` 1 page, `own` 31 in `due`; `name` 1, `key` 1 (earlier firmware's, for the core to erase), `boot` 1, `boot2` 1, `own` 28 in `due_update`).

## Firmware update: the build `due_update`

`eefc.cpp` (update build): image pages through the same IAP with interrupts on (the other bank), each read back; GPNVM2 read by IAP; only the GPNVM change and the reset after it run from RAM (`.ramfunc`, long call, registers only: address 0 may remap at once). Two PlatformIO environments: `due` (default, `default_envs`) linked for `0x80000` as the Arduino core does, `board_upload.maximum_size` 256 KB, no update; `due_update` (`-DOSC_UPDATE=1`, not yet tried on a board) linked for the boot alias at `0x0` (`alias_ld.py`, a pre script, writes the core's `flash.ld` with `rom` at 0x0, 248 KB (the bank less `OSC_RESERVED_PAGES`, 32, from `build_flags`, which `eefc.hpp` takes as `kReservedPages` for the storage and the updater; the script also sets the size limit), into the build folder, with an `ASSERT` that `.relocate`'s load address ends within it), so one image runs from the bank GPNVM2 boots (`eefc::boot_bank()`). It offers `update` (`updater.cpp`, `DueUpdater`: the other bank's first 992 pages, `max` 253952, `chunk` 128, pages put together in eight RAM slots and written whole with interrupts on, a failed eviction failing its DATA; `BEGIN` erases page 0; `activate` checks the vector table — stack pointer in RAM, reset/NMI/hard fault inside the image, so a build for `0x80000` is refused — and the image mark (`check_image_mark` against `kImageMark` in `board.cpp`, `arduino-due` and `OSC_VERSION`, in both builds and also the identity's board and version), and stores the trial; `Apply` sets GPNVM2 and resets). The chip has no fallback: `BootTrial` (record `bank=<b> starts=<n>` in `boot` and `boot2`, written and erased in that order, so a power cut leaves one) counts starts of a new image until the core keeps it (`DueUpdater::keep`, `BootTrial::confirm`) (the record turned `kept`, then both copies erased) — and boots the old bank on any start after the first on trial (`kStarts` 1: section 8 promises that every restart on trial falls back), or at once when a start cannot store its count; a record naming the other bank is dropped; `BEGIN` is refused while on trial. The loop clears GPNVM2 and GPNVM1 whenever the port is at 1200 baud with DTR low, before the Arduino core's `banzai` (which clears only GPNVM1, and only on a control-line request). [`docs/user/src/using/update.md`](../user/src/using/update.md) and [`troubleshooting.md`](../user/src/using/troubleshooting.md) list what is still to be proven on a board.
