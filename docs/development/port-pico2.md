# The Raspberry Pi Pico 2 port

The PlatformIO firmware for the Raspberry Pi Pico 2 and Pico 2 W in `ports/raspberrypi/pico2/`. Building and flashing it: [building.md](building.md#raspberry-pi-pico-2-and-pico-2-w). The parts shared with other ports are in [core.md](core.md), [connections.md](connections.md) and [update.md](update.md).

Sections:

- [Environments and platform](#environments-and-platform)
- [Pins and inputs](#pins-and-inputs)
- [USB](#usb)
- [Flash and storage](#flash-and-storage): partitions, the reserved area, `FlashLock`
- [Start and watchdog](#start-and-watchdog)
- [Firmware update](#firmware-update): A/B with "try before you buy", the build files
- [BOOTSEL](#bootsel)
- [Pico 2 W: two cores](#pico-2-w-two-cores)
- [Pico 2 W: Wi-Fi](#pico-2-w-wi-fi)
- [Pico 2 W: Bluetooth LE](#pico-2-w-bluetooth-le)

## Environments and platform

`ports/raspberrypi/pico2/` is the Raspberry Pi Pico 2 (RP2350) firmware (PlatformIO, `platformio.ini`).

| Environment | What it builds |
| --- | --- |
| `pico2` | USB only; leaves out `src/wifi/` and `src/ble/` by `build_src_filter`. |
| `pico2w` | Adds Wi-Fi and Bluetooth LE with the one flag `-DOSC_RADIO=1`. They come only together, since `src/wifi/network.cpp` drives Bluetooth LE too. |

The platform:

- Max Gerhardt's `platform-raspberrypi`, pinned to a commit;
- with the Arduino-Pico core (`board_build.core = earlephilhower`, the default of the boards `rpipico2` and `rpipico2w`);
- `platform_packages` pins the Arduino-Pico 6.0.0 release archive, since the platform's manifest names a Git checkout that clones the whole Pico SDK.

## Pins and inputs

- Pins are the GPIO numbers named as printed: GP1–GP22, GP26–GP28. No GP0; GP23–25 and GP29 belong to the board.
- Pull-ups only: pull-downs latch on the RP2350 (erratum E9).
- Edges are stamped with `time_us_64()` in the interrupt (`attachInterruptParam`, one handler for all pins) into an `osc::Ring`.
- Pins are driven through the Pico SDK directly, since `pinMode` drives a pin low before `digitalWrite` could set it.

## USB

- USB is the core's `Serial` with `ignoreFlowControl` (DTR low).
- It never writes more than `availableForWrite`, and drops what the host does not take within 5 ms.
- The link counts as closed while TinyUSB is not `tud_ready()`.

## Flash and storage

The uid is the chip's unique id (16 hex digits).

### Partitions

The flash (4 MB) has an RP2350 partition table (`partitions.json`, flashed once with `install.uf2`):

- A at 0x2000 and B at 0x1FC000, 2024 KB each, for two firmware images;
- outside both, the reserved area of 32 KB before Arduino-Pico's EEPROM sector (0x3F7000).

`board_build.filesystem_size = 0`, since Arduino-Pico's OTA stub at the image's start would mount a filesystem beyond the partition. The whole layout is in [building.md](building.md#flash-layout-of-the-pico-2).

The boot ROM maps the running partition to `XIP_BASE`, so everything else (reserved area, other partition) is reached by flash offset through `XIP_NOCACHE_NOALLOC_NOTRANSLATE_BASE` (`flash_storage.hpp`: `reserved_offset`, `flash_read`, `flash_erase`, `flash_program`).

### The reserved area

What survives a restart lives in raw 4 KB sectors of the reserved area:

| Sector | Holds |
| --- | --- |
| 0 | `name` |
| 1–2 | `own` |
| 3 | `settings` |
| 4 | earlier firmware's `key`, erased by the core |
| 5–6 | BTstack's bonds on the Pico 2 W |
| 7 | free |

### Writing

- Sectors are written with interrupts off and the other core idle, hence `flash_misses_edges`.
- Writes go under a `FlashLock`, which reading the BOOTSEL button takes too; else both cores can wait for each other with interrupts off.

## Start and watchdog

- `begin` gets `Start::PowerUp` only for `rp2040.getResetReason()` `PWRON_RESET`.
- Watchdog 1 s (`kWatchdogMs`, `rp2040.wdt_begin`).
- `RESTART` reboots by the watchdog 500 ms after the response (`reboot()` in `board.cpp`, under `FlashLock`).

## Firmware update

`updater.cpp`, `PicoUpdater`, in both environments, only when started from partition A or B of that table: A/B with "try before you buy".

### Writing the image

- Chunk 128; `max_size` a partition.
- `begin` erases the other partition's first sector; `write` erases each further sector at its first block (`osc::SectorEraser`).
- The first sector stays in RAM until `activate`.
- `begin` is refused while on trial.

### `activate` and `Apply`

`activate` takes only an image:

- whose first IMAGE_DEF is an RP2350 Arm executable flagged TBYB;
- that holds this board's image mark once: `check_image_mark` against `kImageMark` in `board.cpp` (`pico2`/`pico2w` and `OSC_VERSION`, also the identity's board and version; [update.md](update.md#the-image-mark)).

It then writes the first sector. `Request::Apply` reboots 500 ms later by `rom_reboot(FLASH_UPDATE, XIP_BASE + partition start)`.

### Trial

- The new firmware runs on trial (`rom_get_boot_info`: buy pending).
- When the core keeps it (`PicoUpdater::keep`), it calls the ROM's explicit buy (from RAM, then `flash_start_xip`). The ROM stops the watchdog, so it is started again.

### Build files

`image.py` (`extra_scripts`) makes:

- `install.uf2`: partition table plus the image in A, `--abs-block` for erratum RP2350-E10;
- `update.bin`: the update image, `firmware.bin` with the TBYB flag, at most a partition.

The ELF, `firmware.bin` and `firmware.uf2` stay unflagged for flashing by hand: `picotool load -x` and the BOOTSEL drive write into the partition that would not boot, then a flash update boot; kept at once.

`picobin.h`/`picoboot_constants.h` come from extra include paths.

## BOOTSEL

- A press on BOOTSEL is `Device::act` at the press (on the Pico 2 W through core 0's `Action::Act`).
- `boot` is `get_rand_32()`.

## Pico 2 W: two cores

On the Pico 2 W the Arduino-Pico core lets Wi-Fi run only on core 0, and joining blocks it (`WiFi.beginNoBlock` still waits for the join, up to `setTimeout`). So the work is split:

| Core | Runs |
| --- | --- |
| core 1 (`setup1`/`loop1`, its own 8 KB stack) | the device, pins and USB |
| core 0 | Wi-Fi, TCP (`WiFiServer`), mDNS (LEAmDNS) and the setup page (`WebServer`) in `src/wifi/` |

The two are linked by `osc::Ring`s (`channels.hpp`).

### Connection numbers

- Core 0 numbers its connections (`new_conn_id`, 2 and up; USB is 1).
- Lines, output and close requests carry the number. Close requests (`close_link`) go through a ring, never a flag: a newer connection must not be closed in place of the old one.
- Core 1 keeps which numbers are TCP or Bluetooth LE.
- TCP has three slots: when the device has more than two TCP connections, core 1 closes `to_close(Tcp, 2)`.
- Connection changes to core 1 are never dropped: when the ring is full they wait in a backlog on core 0 (`flush_posts`).
- `tcp_close`/`ble_close` send the output taken before the close first.

### Settings

The Pico 2 W declares `radio_settings(true, true)` with `RadioSettingsPort`. The radio settings live in the device on core 1, which:

- hands core 0 those in force at start (`publish_start`); core 0's `setup` waits for it, and starts only the radios `radios` allows;
- carries out what core 0 asks (`ask_device`, waiting up to 5 s):
  - the setup page's network (`Device::change`);
  - BOOTSEL pressed (`Device::act`);
  - BOOTSEL held 5 s: network forgotten, `radios` back to all (`Device::reset_settings`); core 0 then forgets the bonds and reboots.

### Switching radios

- Core 1 runs `RadioPlan` every round and hands core 0 the radios to keep on (`want_radios`).
- Core 0 switches:
  - Wi-Fi off (TCP, mDNS, access point, station) and on (joining from the loop);
  - Bluetooth LE off (advertising, every link, the flag `switched_on` under the CYW43 lock so the callbacks disconnect new links) and on.
- A join blocks core 0 up to 20 s (`CYW43::begin` waits, and a shorter time-out gives the network up) while BTstack keeps taking links. So core 1 also follows the plan before every message from core 0 (`follow_plan`): it refuses `Opened` over a radio that is off (`close_link`, never `device.opened`) and closes those open.

## Pico 2 W: Wi-Fi

The Wi-Fi flow follows the ESP32 port ([port-esp32.md](port-esp32.md#wi-fi-the-setup-page-and-mdns)):

- the access point only while no network is set;
- a lost network tried again every 30 s;
- the page from `osc::setup`, served only to requests sent to the access point's address from its subnet, and not from the joined network's (`from_access_point`);
- the setup button is BOOTSEL;
- the access point is `192.168.4.1` by `softAPConfig` (Arduino-Pico's default differs).

The WiFi headers need `-Wno-overloaded-virtual`.

## Pico 2 W: Bluetooth LE

Bluetooth LE is in `src/ble/`, pico2w only: `-DOSC_RADIO=1 -DPIO_FRAMEWORK_ARDUINO_ENABLE_BLUETOOTH`, which links `liblwip-bt.a`. It uses BTstack directly, not Arduino-Pico's `BLE` library, which offers no pairing decision, flow control or bond removal.

### BTstack and its lock

BTstack runs in the CYW43's low-priority interrupt on core 0, under the CYW43 async-context lock:

- the loop calls BTstack only holding it (`StackLock`);
- callbacks hand bytes and connection changes to the loop through an `osc::Ring`;
- HostMessages carry an `osc::Transport` (Tcp, Ble);
- the loop's streams follow the links' state under the lock every round (`follow_links`), so a change lost in the callbacks' ring does no harm.

### Links

- Two links: `MAX_NR_HCI_CONNECTIONS` of Arduino-Pico's BTstack, built into its library; `gap_set_max_number_peripheral_connections(2)` keeps advertising while one is free.
- Each link has its own number, `LineReader` and `Outbox`.
- With no third link to make room with, core 1 (`make_ble_room`) disconnects `oldest_inactive(Ble)` `kBleCrowdedFor` (10 s) after it opened while both are taken.
- The scan response is `ble::scan_response(uid, name)`.

### Output in chunks

Core 1 hands the output to core 0 in chunks of whole lines (`send_to` in `channels.cpp` with `next_piece`):

- a line longer than a chunk, only plain text, is cut short;
- the first chunk of each text is marked;
- core 0 adds them with `add_lines`, none after the first line left out of a text.

TCP goes the same way: its slots take each chunk's whole lines, up to 8 KB waiting, none after the first left out of a text, and close a host that takes nothing for 3 s, as the ESP32 does.

### Security and pairing

- `sm_set_request_security(true)` asks for security at once.
- A link not subscribed on an encrypted link within `Pairing::subscribe_within` is disconnected (extended when the pairing window opens).
- A link whose pairing or re-encryption fails outside the window is disconnected at once.
- Pairing is decided at `SM_EVENT_JUST_WORKS_REQUEST`: `sm_just_works_confirm`, or `sm_bonding_decline` and the loop disconnects the link.
- The CCCD of the characteristic from the device is dynamic and handled in the write callback.
- Arduino-Pico's BTstack is built without LE Secure Connections, so pairing is legacy Just Works.

### Bonds

- BTstack's TLV store would sit in an 8 KB array inside the program image (`cores/rp2040/sdkoverride/btstack_flash_bank.cpp`, wiped by every flash).
- `ble/bond_flash.cpp` defines `pico_flash_bank_instance` instead, so the core's object is not linked, on sectors 5–6 of the reserved area ([above](#the-reserved-area)).
- BTstack writes them from the interrupt on core 0, so `FlashLock` on core 0 takes the CYW43 lock before its mutex (lock order: CYW43, then flash). Else that interrupt could preempt a core-0 holder of the flash mutex and wait forever.

### Wi-Fi while a host is subscribed

While a BLE host is subscribed, `network.cpp` does not retry joining Wi-Fi (a try blocks core 0 up to 20 s).
