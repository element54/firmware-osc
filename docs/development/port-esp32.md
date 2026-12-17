# The ESP32 port

The ESP-IDF firmware for the ESP32-C3, the ESP32-S3 and the Waveshare ESP32-S3-ETH-8DI-8RO in `ports/espressif/esp32/`. Building and flashing it: [building.md](building.md#esp32-c3-and-esp32-s3). The parts shared with other ports are in [core.md](core.md), [connections.md](connections.md) and [update.md](update.md).

Sections:

- [Tasks and queues](#tasks-and-queues): the core task, the GPIO interrupt, connection numbers, requests from the device
- [Wi-Fi, the setup page and mDNS](#wi-fi-the-setup-page-and-mdns)
- [Storage and start](#storage-and-start)
- [Radios](#radios)
- [Pins and boards](#pins-and-boards)
- [TCP](#tcp)
- [Bluetooth LE](#bluetooth-le): NimBLE, links, opening and closing, the pairing rule
- [The BOOT button and restarts on request](#the-boot-button-and-restarts-on-request)
- [Firmware update](#firmware-update): partitions, `activate`, rollback
- [Restarts, panics and the expander](#restarts-panics-and-the-expander)
- [Sockets, power saving and sizes](#sockets-power-saving-and-sizes)
- [The Waveshare board and Ethernet](#the-waveshare-board-and-ethernet)

## Tasks and queues

`ports/espressif/esp32/main/` is the ESP-IDF firmware.

### The core task

One task owns the `osc::Device`:

- it polls it right after the edges are taken in, so chaos inputs do not wait for host lines or flash writes, and again each round;
- it is subscribed to the ESP-IDF task watchdog (5 s with panic, `sdkconfig.defaults`).

It is fed through queues by:

- **the GPIO interrupt:** edges are stamped there. The service is installed with `ESP_INTR_FLAG_IRAM`, and `edge_isr` is in IRAM with `flatten`, all it reaches in IRAM or internal RAM, so it runs while NVS or update writes have the flash cache off;
- **USB Serial/JTAG:** no console; ESP-IDF logs go as plain text to the active connection;
- **TCP** ([below](#tcp));
- **Bluetooth LE** ([below](#bluetooth-le));
- **the changes made at the device.**

### Messages (`messages.hpp`)

`HostMessage` carries a `ConnId`, each connection a number of its own:

| Connection | Numbers |
| --- | --- |
| USB | 1 |
| TCP over Wi-Fi | from 0x1000 |
| BLE | from 0x2000 |
| TCP over Ethernet | from 0x3000 |

`medium_of` reads the medium from the number, so the number tells `RadioPlan` what the active connection runs over.

- `DeviceRequest` comes from the setup page and the button (`WifiNetwork`, `Reset`, `Act`); `ask_core` waits until the core task carried it out.
- `Opened`/`Closed` are never dropped: they wait for room, and lines and logs leave places in the queue for them.

## Wi-Fi, the setup page and mDNS

The port declares `radio_settings(true, true)`, and `ethernet_settings()` on a board with Ethernet, with `NetworkSettingsPort` ([connections.md](connections.md#radio-and-ethernet-settings-radioplan)).

### Joining or the access point

- Wi-Fi joins the network of the settings `wifi_ssid`/`wifi_password`, and only ever joins it again when it is lost.
- Only while none is set, it opens a setup access point with a page. The page changes the settings through `Device::change` (a change at the device, refused by the port as at `SET`); the core task restarts 1.5 s later.

### The setup page

- The page's `httpd` runs only while the access point is open. A task of its own (`page_task`) starts and stops it, so that no task the page may wait for stops it.
- It refuses requests whose local address is not the access point's, or whose peer is no station of the access point (by its DHCP lease).
- `state_lock` keeps Wi-Fi on/off and the access point flag together, with `esp_wifi_*` called outside it.

### mDNS

Once it has an address, `discovery.cpp` (shared with Ethernet) announces the device by mDNS:

- the `espressif/mdns` component, pinned in `dependencies.lock.<target>`: one lock file per target through the build property `DEPENDENCIES_LOCK`, so switching targets changes no checked-in file;
- it re-announces by itself when Wi-Fi joins again.

## Storage and start

- Storage is NVS namespace `osc` (`name`, `settings`, `own`).
- `begin` gets `Start::PowerUp` only for `ESP_RST_POWERON`.
- `boot` comes from `esp_random`.

## Radios

- A radio that `radios` leaves out is never started. No Wi-Fi means no TCP either, but over Ethernet.
- The core task asks `RadioPlan` with the medium of `device.active()` before each host message and once a round, and switches:
  - **Wi-Fi** by `esp_wifi_stop`/`esp_wifi_start` (`wifi_power`: closes every TCP connection over Wi-Fi and the access point; the event handler ignores events while off);
  - **Bluetooth LE** by stopping advertising and disconnecting its links (`ble_power`; the controller stays enabled).
- The core ends the connections of a radio it switches off at once, and refuses new ones over a radio that is off.

## Pins and boards

- A released pin is an input without pull (`gpio_config`, not `gpio_reset_pin`, which leaves the pull-up on).
- GPIO 21 on the C3 is offered as an input only (the ROM prints on it at start).
- The pins a track may use and the BOOT button are chosen in `board.cpp`:
  - per chip (`CONFIG_IDF_TARGET_*`);
  - or per board with the `OSC_BOARD` choice (`main/Kconfig.projbuild`, defaults files in `ports/espressif/esp32/boards/`).
- Any other chip fails to build.

## TCP

`tcp_link.cpp`:

- **Connections:** the task accepts up to `kTcpConnections` + 1 (3 + 1) and posts each opened; the core keeps 3 and closes `to_close(Tcp, 3)` beyond.
- **Closing** goes by connection number through a queue, after what was sent before, so a connection accepted meanwhile is never closed in its place. A close takes in what was sent before it first.
- **Sending** goes through a message buffer of number, first-piece flag and piece:
  - `tcp_send` cuts the output into pieces of whole lines with `next_piece` and drops the rest of it from the first piece that finds no room;
  - the TCP task adds each piece's whole lines as fit, none after the first left out of an output (`cut`).
- **Sends never wait:** each client has a queue of up to 4 KB that goes out as far as the socket takes it, and a client that takes nothing for 3 s is closed.

## Bluetooth LE

Bluetooth LE is NimBLE (`ble.cpp`).

### Configuration (`sdkconfig.defaults`)

- Peripheral only, three connections. The core task keeps `kBleLinks` (2) and closes `to_close(Ble, 2)` beyond, as for TCP, so a host whose link broke unnoticed finds room again (a stranger reconnecting at once can still win the slot). `ble.hpp` fails to build with an `sdkconfig` of another number.
- Bonds in NVS, MTU 247, its log at warnings.

### Service and advertising

- The OSRP service with `WRITE_ENC` and `NOTIFY_INDICATE_ENC`, so the CCCD needs encryption too.
- Advertising data with the service UUID; scan response `ble::scan_response(uid, name)` (`ble_gap_adv_rsp_set_data`).

### Links

- A slot per link (handle, number, subscribed, MTU, deadline) under a mutex.
- A `LineSplitter` per slot (host task) and an `Outbox` per number (core task; `ble_send` takes the device's output with `add_lines`).
- The core task sends notifications itself (`ble_gatts_notify_custom`, stopping when no mbuf is free).

### Opening and closing

- **On connect** it asks for security (`ble_gap_security_initiate`) and sets a deadline of `Pairing::subscribe_within`; `ble_pump` disconnects a link not subscribed on an encrypted link by then.
- **The link opens** (`device.opened(…, Transport::Ble)`) when it subscribes on an encrypted link. Writes before are dropped.
- **It closes** on disconnect, or on unsubscribe; then it gets a new number and `subscribe_within` to subscribe again.
- Opening the pairing window extends the deadlines of links made before.

### The pairing rule

NimBLE has no hook to refuse a pairing request, so `ble_pump` (core task, every round) sets `ble_hs_cfg.sm_sec_lvl`:

- to 1 when pairing is not allowed: NimBLE then answers every pair request "not supported" (restoring encryption from a bond is unaffected);
- to 0 when it is.

NimBLE then refuses without an event, so while pairing is not allowed `ble_pump` disconnects a link not encrypted 5 s after the security request (section 3.2). Not less: some bonded centrals encrypt only after service discovery. It does the same on a failed encryption.

Repeat pairing is allowed only while pairing is allowed, deleting the old bond.

## The BOOT button and restarts on request

The BOOT button is polled in `button.cpp` (`osc::Button`):

- **A press** opens pairing and is an action at the device (`DeviceRequest::Act`, `Device::act`), both at the press.
- **Held 5 s on top** (a `DeviceRequest::Reset`): sets the settings (radios, and Ethernet on the Waveshare board) to their defaults with `Device::reset_settings`, forgets bonds (`ble_store_clear`, and NimBLE's NVS namespace `nimble_bond` also when NimBLE is not started) and restarts.

`take_request()`: `Restart` and `Apply` restart after 200 ms of sending.

## Firmware update

`ota.cpp`, `OtaUpdater`.

### Partitions

`partitions.csv`:

- `nvs` and `phy_init` at ESP-IDF's default offsets;
- `ota_0` at 0x10000 and `ota_1`, 1984 KB each;
- `otadata` at the end of 4 MB.

### Writing the image

- The image goes to `esp_ota_get_next_update_partition` through `esp_partition_*`. No `esp_ota_begin`: blocks come in any order.
- Chunk 160.
- Each 4 KB sector is erased when the first block reaches it (`osc::SectorEraser`).

### `activate`

`activate` checks:

- the image header's chip id;
- the `esp_app_desc_t` project name;
- the image mark: `check_image_mark` against `kImageMark` in `board.cpp`, made of `OSC_BOARD_NAME` from `board.hpp` (at most 16 bytes, e.g. `esp32c3`, or `esp32-s3-8di-8ro` for the Waveshare board) and `OSC_VERSION` (`PROJECT_VER`, by `main/CMakeLists.txt`); these are also the identity's board and version ([update.md](update.md#the-image-mark)).

Then `esp_ota_set_boot_partition` verifies it.

### Trial and rollback

With `CONFIG_BOOTLOADER_APP_ROLLBACK_ENABLE`:

- An image on trial (`running_firmware_on_trial`: `ESP_OTA_IMG_PENDING_VERIFY`) is kept by the core through `OtaUpdater::keep` (`keep_running_firmware`, `esp_ota_mark_app_valid_cancel_rollback`); any reset before rolls back.
- `OtaUpdater::on_trial` is ESP-IDF's pending-verify state of the running image.
- `report_rollback` (the core task's `watch_trial`) tells the first active host of a boot about an image rolled back from, once per image (its ELF SHA-256 in NVS namespace `osc-ota`).

Without a second slot, no `update`.

## Restarts, panics and the expander

### Restarts

Every restart the firmware makes (also `UPDATE APPLY`, the button, the setup page) goes through the core task and first lets go of the outputs (`release_outputs`). The reason: `esp_restart` resets the CPUs only, so the chip's GPIOs (whose output drivers `release_gpio_outputs` switches off) and the Waveshare relays on the expander would keep their level through a restart.

### Panics

A panic (the task watchdog's too) restarts without the core task:

- `main/CMakeLists.txt` wraps `esp_panic_handler` (`-Wl,--wrap`);
- `__wrap_esp_panic_handler` (`board.cpp`) lets go of the outputs first, once, with register writes only (other core stalled, interrupts off, no driver or FreeRTOS):
  - `release_gpio_outputs`;
  - on the Waveshare board, `Tca9554::release_all_polled`: I2C by hand on the bus pins taken from the peripheral, nine clocks to free SDA, output register 0, then every port an input; each write tried three times, a few ms at most; best effort.

### The expander

The expander (`Tca9554`):

- tries a write three times, marks itself stale on failure, and sends both registers again every round (`outputs_stuck`);
- stale for 1 s, the core task restarts, once per failure (`stuck_restart` in RTC no-init memory).

## Sockets, power saving and sizes

- **Sockets:** `CONFIG_LWIP_MAX_SOCKETS=12` (TCP 1 + 4, the setup page's `httpd` 3 + 3 with `max_open_sockets = 3`).
- **Power saving:** Wi-Fi keeps `WIFI_PS_NONE`. With Bluetooth on, ESP-IDF's coexistence shares the radio in time slices anyway; edges are stamped in the interrupt, so timing does not suffer.
- **Sizes**, of the 1984 KB slot, with Bluetooth:

  | Build | App |
  | --- | --- |
  | ESP32-C3 | about 1.19 MB |
  | S3 | about 1.10 MB |
  | Waveshare with Ethernet | 1.18 MB |

  The start-up log line gives the free heap.

## The Waveshare board and Ethernet

### Relays

The Waveshare ESP32-S3-ETH-8DI-8RO's relays (and those of its PoE version ESP32-S3-POE-ETH-8DI-8RO, the same pins) are on a TCA9554 expander (`expander.cpp`), numbered 49–56 past the chip's GPIOs ([above](#the-expander)).

### Ethernet

`ethernet.cpp` is built only with `CONFIG_OSC_ETHERNET`, which the Waveshare board selects. Elsewhere `ethernet.hpp` has empty stand-ins, and the component `espressif/w5500`, fetched for every ESP32-S3, is not linked.

- **Chip:** W5500 on SPI2 (SCLK 15, MISO 14, MOSI 13, CS 16, INT 12, RST 39); its receive task runs at priority 8, below the core task's 10.
- **A chip that does not answer** is logged, and `ethernet_cable().present` stays false.
- **`watch`** runs in lwIP's TCP/IP task every 250 ms, keeps the state of the cable for the core task and carries out `LinkLocalFallback` ([connections.md](connections.md#ethernet-settings)). Not lwIP's AUTOIP, which would apply to Wi-Fi too, nor `acd_start`, which ESP-IDF replaces by a check for DHCP only. It does not touch the address while DHCP checks an offered one.
- **`over_ethernet`** tells a TCP connection's medium when it is accepted, by the local address it came to.
- No option switches Ethernet off.
