# Third-party code in the firmware images

<!-- ANCHOR: body -->
OSC's own code is under the [MIT License](https://github.com/element54/firmware-osc/blob/main/LICENSE). A firmware image built
from it also contains code of others, linked in from the SDK or core of its
board. This file lists it per board, with its licence; the licence texts are
in [`licenses/`](https://github.com/element54/firmware-osc/tree/main/licenses). Every release carries this file and
`osc-<version>-licenses.zip` (this file, `LICENSE` and `licenses/`) beside
the images.

The list was checked against the sources the builds use: ESP-IDF 6.1.1
(the `espressif/idf:v6.1.1` image of CI), the components pinned in
`ports/espressif/esp32/dependencies.lock.<target>`, PlatformIO's `atmelsam`
9.1.0 for the Arduino Due and Arduino-Pico 6.0.0 for the Pico 2 and Pico 2 W
(both pinned in the port's `platformio.ini`), and what the linker took from
them (the map file and symbols of the images). Check it again when one of
these versions changes or a port starts to use another part of its SDK.

## ESP32-C3, ESP32-S3 and Waveshare ESP32-S3-ETH-8DI-8RO

ESP-IDF 6.1.1 (<https://github.com/espressif/esp-idf/tree/v6.1.1>),
unchanged.

| Code | Licence | Text |
| --- | --- | --- |
| ESP-IDF (Espressif Systems): the bootloader, drivers, the system, NVS, `esp_netif`, the HTTP server, and Espressif's libraries for Wi-Fi, the Bluetooth controller, the PHY and coexistence, which ESP-IDF ships as binaries | Apache-2.0 | `Apache-2.0.txt` |
| FreeRTOS kernel 10.5.1 (Amazon, with Espressif's changes) | MIT | `FreeRTOS-Kernel.txt` |
| lwIP 2.2.0 (Swedish Institute of Computer Science) | BSD-3-Clause | `lwIP.txt` |
| Apache Mynewt NimBLE, the Bluetooth LE host | Apache-2.0, with its NOTICE | `NimBLE-LICENSE.txt`, `NimBLE-NOTICE.txt` |
| TinyCrypt (Intel), for Bluetooth LE pairing | BSD-3-Clause | `TinyCrypt.txt` |
| Mbed TLS 4.1.1 and TF-PSA-Crypto 1.1.1, the cryptography of Wi-Fi | Apache-2.0 OR GPL-2.0-or-later, used under Apache-2.0 | `Apache-2.0.txt` |
| wpa_supplicant (Jouni Malinen and contributors), Wi-Fi security | BSD-3-Clause | `wpa_supplicant.txt` |
| Parts of FreeBSD's net80211 in Espressif's Wi-Fi library (Sam Leffler, Errno Consulting) | BSD | `net80211.txt` |
| HTTP parser (from NGINX; Joyent and Node contributors) | MIT | `http_parser.txt` |
| TLSF memory allocator (Matthew Conte) | BSD-3-Clause | `TLSF.txt` |
| picolibc, the C library of ESP-IDF's toolchain | BSD-style, per file | `picolibc.txt` |
| ESP32-S3 only: the Xtensa HAL (Tensilica) | MIT | `Xtensa-HAL.txt` |
| `espressif/mdns` 1.15.1, mDNS | Apache-2.0 | `Apache-2.0.txt` |
| Waveshare ESP32-S3-ETH-8DI-8RO only: `espressif/w5500` 2.0.1 and `espressif/wiznet_common` 1.1.0, the Ethernet driver | Apache-2.0 | `Apache-2.0.txt` |
| GCC's runtime libraries (`libgcc`, `libstdc++`) | GPL-3.0-or-later with the GCC Runtime Library Exception | none needed |

## Arduino Due (builds `due` and `due_update`)

PlatformIO's `atmelsam` 9.1.0 with the Arduino SAM core 1.6.12
(PlatformIO package `platformio/framework-arduino-sam`, the source of
<https://github.com/arduino/ArduinoCore-sam>), unchanged, and the GNU Arm
Embedded toolchain 7-2017-q4 (GCC 7.2.1).

| Code | Licence | Text |
| --- | --- | --- |
| Arduino SAM core 1.6.12: the core (`cores/arduino`) and the variant `arduino_due_x` | LGPL-2.1-or-later | `LGPL-2.1.txt` |
| The core's USB stack (Peter Barrett) | ISC-style | `Arduino-USB-Peter-Barrett.txt` |
| `libsam` and the CMSIS device files (Atmel), linked from the core's variant | SAM Software Package License | `Atmel-SAM.txt` |
| CMSIS core headers V2.11 (ARM): inline functions | ARM's notice in the header: freely distributed within tools for Cortex-M processors | in the header |
| newlib, the C library of the toolchain | BSD-style, per file | `newlib.txt` |
| GCC's runtime libraries | GPL-3.0-or-later with the GCC Runtime Library Exception | none needed |

## Raspberry Pi Pico 2 and Pico 2 W

Arduino-Pico 6.0.0
(<https://github.com/earlephilhower/arduino-pico/releases/tag/6.0.0>, the
release archive `platformio.ini` names) with the Raspberry Pi Pico SDK
2.3.0 it carries, unchanged, and its toolchain (GCC 16.1.0, newlib 4.6.0).

Both boards:

| Code | Licence | Text |
| --- | --- | --- |
| Arduino-Pico core 6.0.0 (Earle F. Philhower, III, and others), with ArduinoCore-API and the OTA stub at the start of the image | LGPL-2.1-or-later | `LGPL-2.1.txt` |
| Raspberry Pi Pico SDK 2.3.0 | BSD-3-Clause | `Pico-SDK.txt` |
| TinyUSB 0.18.0 (hathach), USB | MIT | `TinyUSB.txt` |
| newlib 4.6.0, the C library of the toolchain | BSD-style, per file | `newlib.txt` |
| GCC's runtime libraries | GPL-3.0-or-later with the GCC Runtime Library Exception | none needed |

Pico 2 W only (Wi-Fi and Bluetooth LE):

| Code | Licence | Text |
| --- | --- | --- |
| Arduino-Pico's libraries `WiFi` and `WebServer` and its lwIP glue (from the ESP8266 and ESP32 Arduino cores) | LGPL-2.1-or-later | `LGPL-2.1.txt` |
| LEAmDNS, mDNS | MIT | `LEAmDNS.txt` |
| The DHCP server of the setup access point (MicroPython, Damien P. George) | MIT | `MicroPython-dhcpserver.txt` |
| lwIP 2.2.1 | BSD-3-Clause | `lwIP.txt` |
| CYW43 driver 1.1.0 (George Robotics), with the firmware of the board's CYW43439 Wi-Fi and Bluetooth chip that it carries | its own licence, or Raspberry Pi's licence for its chips (below) | `cyw43-driver.txt`, `cyw43-driver-Raspberry-Pi.txt` |
| BTstack (BlueKitchen), the Bluetooth LE host | its own licence, or Raspberry Pi's licence for its boards (below) | `BTstack.txt`, `BTstack-Raspberry-Pi.txt` |
| micro-ecc (Kenneth MacKay), part of BTstack | BSD-2-Clause | `micro-ecc.txt` |
| Rijndael (Philip J. Erdelsky), part of BTstack | public domain | none |

### BTstack and the CYW43 driver

Neither is open source in the usual sense. Their own licences
(`BTstack.txt`, `cyw43-driver.txt`) allow any redistribution, use or
modification only for personal benefit, not for any commercial purpose or
monetary gain. Raspberry Pi grants other terms for its own hardware, and
the Pico 2 W image relies on those:

- **CYW43 driver** (`cyw43-driver-Raspberry-Pi.txt`): Raspberry Pi Ltd
  licenses it for use solely with its RP2040 or any other semiconductor
  device it produces (the Pico 2 W's RP2350 is one); it may only be used
  and redistributed, in source or binary form, in conjunction with such a
  device, and a binary must reproduce the notice.
- **BTstack** (`BTstack-Raspberry-Pi.txt`): Raspberry Pi grants every
  purchaser of a Pico W, Pico WH, Pico 2 W, Pico 2 WH or RM2 a licence to
  use, copy, modify and distribute BTstack with or in these products and
  in products that use or derive from them. Any use outside them is not
  covered.

So the Pico 2 W image may be used and passed on for a Raspberry Pi Pico 2 W
(or Pico 2 WH), the board it is built for, and only there. Anything else
(another chip or board, or these parts taken out of the image) falls back to
the non-commercial terms of their own licences; ask BlueKitchen and George
Robotics for a commercial licence then. The Pico 2 image contains neither.

## How the conditions are met

- **Notices.** This file and the licence texts in `licenses/` go with every
  release (above). Apache-2.0 asks for the licence and any NOTICE file:
  NimBLE's NOTICE is included; ESP-IDF, the Espressif components and Mbed TLS
  ship none.
- **Unchanged.** ESP-IDF, the Espressif components and both Arduino cores
  are linked as published, at the versions named here; OSC changes none of
  their files (its ports only configure them: `sdkconfig.defaults`,
  `platformio.ini`).
- **LGPL-2.1** (the Arduino SAM core, the Arduino-Pico core and its
  libraries `WiFi` and `WebServer`): the images link them statically, so a
  user must be able to change them and link the firmware again (section 6).
  The complete source of the rest of the image is public: this repository
  at the release's tag (its source archive is part of every GitHub
  release), under the MIT License. The cores are the published versions
  named above. To link again with a changed core: check out the tag, change
  the core in PlatformIO's package folder (`~/.platformio/packages/`) or
  point `platform_packages` in the port's `platformio.ini` at the changed
  copy, and build with `pio run -e <environment>` (the port's README).
- **Mbed TLS** is used under Apache-2.0, of its two licences.
- **GPL.** No code under the GPL is in any image apart from GCC's runtime
  libraries, whose exception puts no conditions on the image.
<!-- ANCHOR_END: body -->
