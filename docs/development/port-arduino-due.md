# The Arduino Due port

The PlatformIO firmware for the Arduino Due in `ports/arduino/due/`. Building and flashing it: [building.md](building.md#arduino-due). The parts shared with other ports are in [core.md](core.md) and [update.md](update.md).

Sections:

- [The loop and the inputs](#the-loop-and-the-inputs)
- [Pins](#pins)
- [USB](#usb)
- [Start, restart and features](#start-restart-and-features)
- [Storage](#storage)
- [Firmware update: the build `due_update`](#firmware-update-the-build-due_update): the two builds, writing the other bank, the boot trial

## The loop and the inputs

`ports/arduino/due/` is the Arduino Due firmware (PlatformIO, `platformio.ini`).

- C++17 instead of the core's default C++11, so `Arduino.h` comes after the standard headers and `min`/`max` are undefined.
- The Arduino loop owns the `osc::Device` (`main.cpp`).
- Every input pin has an interrupt handler of its own (`board.cpp`, one template instance per pin). It stamps the edge with `micros()` into an `osc::Ring`; the loop widens it to 64 bits by `osc::WideClock` (a stamp a little after the loop's reading counts as now).

## Pins

Pins are numbered and named as the Arduino does: D2–D53, A0–A11 as 54–65. No D0/D1, DAC or CAN pins.

## USB

- OSRP runs on the native USB port only. The host keeps DTR low, so `SerialUSB` would send nothing; `usb_link.cpp` writes to the CDC endpoint itself, dropping what the host does not take within 5 ms.
- The USB link is the core's one `Serial` connection, opened while the host has the port configured (`USBDevice.configured()`). A bus reset closes it; an unplugged Due on its own power does not notice.
- Its end changes nothing.

## Start, restart and features

- `boot` comes from the SAM3X's TRNG.
- `begin` gets `Start::PowerUp` only for RSTC_SR.RSTTYP 0 (general reset).
- The Due has no button for `act`.
- `take_request()` (`Restart`, `Apply`) waits up to 50 ms for the host to take the response, detaches USB and resets the chip.
- Features: a buffer of `kMinBuffer` (64) events (event texts are on the heap of 96 KB RAM), `flash_misses_edges`; no settings.
- The hardware watchdog is on (1 s, `watchdogSetup`).

## Storage

- The uid is the chip's unique identifier.
- What survives a restart lives in the last 32 pages of the second flash bank. `flash_storage.cpp` is only the page access under `osc::PagedStorage`, through the ROM's IAP with interrupts off.

Regions, in pages:

| Region | `due` | `due_update` |
| --- | --- | --- |
| `name` | 1 | 1 |
| `key` (earlier firmware's, for the core to erase) | – | 1 |
| `boot` | – | 1 |
| `boot2` | – | 1 |
| `own` | 31 | 28 |

The addresses are in [building.md](building.md#flash-layout-of-the-due).

## Firmware update: the build `due_update`

### Two builds

Two PlatformIO environments:

| Environment | Linked for | Update |
| --- | --- | --- |
| `due` (default, `default_envs`) | `0x80000`, as the Arduino core does; `board_upload.maximum_size` 256 KB | no |
| `due_update` (`-DOSC_UPDATE=1`, not yet tried on a board) | the boot alias at `0x0` | `update` |

How `due_update` is linked:

- `alias_ld.py`, a pre script, writes the core's `flash.ld` into the build folder, with `rom` at 0x0, 248 KB: the bank less `OSC_RESERVED_PAGES` (32, from `build_flags`, which `eefc.hpp` takes as `kReservedPages` for the storage and the updater).
- The script also sets the size limit, and adds an `ASSERT` that `.relocate`'s load address ends within it.
- So one image runs from the bank GPNVM2 boots (`eefc::boot_bank()`).

### Writing the other bank

`eefc.cpp` (update build):

- image pages through the same IAP with interrupts on (the other bank), each read back;
- GPNVM2 read by IAP;
- only the GPNVM change and the reset after it run from RAM (`.ramfunc`, long call, registers only: address 0 may remap at once).

### The updater

`updater.cpp`, `DueUpdater`:

- the other bank's first 992 pages, `max` 253952, `chunk` 128;
- pages put together in eight RAM slots and written whole with interrupts on; a failed eviction fails its DATA;
- `BEGIN` erases page 0; `BEGIN` is refused while on trial;
- `activate` checks:
  - the vector table: stack pointer in RAM, reset/NMI/hard fault inside the image, so a build for `0x80000` is refused;
  - the image mark: `check_image_mark` against `kImageMark` in `board.cpp` (`arduino-due` and `OSC_VERSION`, in both builds and also the identity's board and version; [update.md](update.md#the-image-mark));
  
  and stores the trial;
- `Apply` sets GPNVM2 and resets.

### The boot trial

The chip has no fallback, so `BootTrial` keeps one:

- **The record:** `bank=<b> starts=<n>` in `boot` and `boot2`, written and erased in that order, so a power cut leaves one.
- **Counting:** it counts starts of a new image until the core keeps it (`DueUpdater::keep`, `BootTrial::confirm`): the record is turned `kept`, then both copies are erased.
- **Falling back:** it boots the old bank on any start after the first on trial (`kStarts` 1: section 8 promises that every restart on trial falls back), or at once when a start cannot store its count.
- A record naming the other bank is dropped.

### 1200 baud

The loop clears GPNVM2 and GPNVM1 whenever the port is at 1200 baud with DTR low, before the Arduino core's `banzai` (which clears only GPNVM1, and only on a control-line request).

### Not yet proven

[`docs/user/src/using/update.md`](../user/src/using/update.md) and [`troubleshooting.md`](../user/src/using/troubleshooting.md) list what is still to be proven on a board.
