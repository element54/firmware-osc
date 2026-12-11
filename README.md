# OSC: Open Slot Central

Open firmware for a slot-car track controller that speaks
[OSRP, the Open Slot Racing Protocol](https://github.com/element54/osrp). It reports the sensors of
an analog track with microsecond timestamps, switches the track power and
other outputs, and cuts the power by itself when a chaos button is pressed
(OSRP links). It speaks OSRP over USB, TCP and Bluetooth LE. SlotPilot
talks to it as the controller kind `osrp_serial` or `osrp_tcp`.

Licensed under GPL-3.0-or-later (see [LICENSE](LICENSE)).

## Status

| Part | State |
| --- | --- |
| OSC core (`lib/osc-core`): lines, session, configuration, debouncing, events with acknowledgement and resending, outputs, safe state, links, stored configuration | done, tested on the host |
| Simulator on the host (`osc_sim`, OSRP over TCP) | done |
| ESP-IDF firmware for the ESP32-C3 and ESP32-S3 (`ports/espressif/esp32/main`): GPIO edges stamped in the interrupt, USB Serial/JTAG, Wi-Fi with a setup access point, TCP on port 7350, mDNS, storage in NVS | builds; not yet tried on a board |
| Arduino Due firmware (`ports/arduino/due/`, PlatformIO): pin edges stamped in the interrupt, the native USB port, storage in flash | builds; not yet tried on a board |
| Raspberry Pi Pico 2 and Pico 2 W firmware (`ports/raspberrypi/pico2/`, PlatformIO with the Arduino-Pico core): pin edges stamped in the interrupt, USB, storage in flash; on the Pico 2 W also Wi-Fi with a setup access point, TCP on port 7350, mDNS | builds; not yet tried on a board |
| Bluetooth LE (ESP32-C3, ESP32-S3, Pico 2 W): the OSRP service, pairing with bonding, beside Wi-Fi | builds; not yet tried on a board |
| Firmware update | later |

It runs on the ESP32-C3, the ESP32-S3, the Arduino Due and the Raspberry
Pi Pico 2 and Pico 2 W; the first board is an ESP32-C3.
Boards with inputs and relays of their own are chosen when building
(`menuconfig`, "OSC board"): so far the Waveshare ESP32-S3-ETH-8DI-8RO and
its PoE version ESP32-S3-POE-ETH-8DI-8RO.
The core has no hardware code and lives outside the ports, so other
ESP32 chips and other microcontrollers (a port sits in `ports/`, in a
folder of its maker) only need the glue.

## Layout

- `lib/osc-core/`: the OSC core in C++17 without hardware, shared by every
  port; an ESP-IDF component in `ports/espressif/esp32/`, a plain library elsewhere. The
  firmware hands it the host's lines, the input edges and the time
  (`osrp::Device`) and reaches the pins and the flash through
  `osrp::Hardware` and `osrp::Storage`. What every port needs around it
  is there as well: bytes into lines (`osrp::LineReader`), which of
  several links a host talks over (`osrp::Links`), storage in pages of raw
  flash (`osrp::PagedStorage`) and a lock-free ring for input edges from
  an interrupt (`osrp::Ring`), lost edges told to the host.
  What every Bluetooth LE link shares is in the core too: the service,
  pieces of the MTU, the advertised name and when a host may pair.
- `host/`: the tests of the core on the host, against the language-neutral
  [test vectors](https://github.com/element54/osrp/tree/main/test-vectors) of the
  OSRP specification (the `osrp/` submodule): the lines, and whole
  conversations with a host played line by line. Also the simulator.
- `ports/espressif/esp32/`: the ESP-IDF firmware for the ESP32-C3 and ESP32-S3 (`main/`).
- `ports/arduino/due/`: the firmware for the Arduino Due, built with PlatformIO
  on the Arduino core; the OSC core is a library to it
  (`lib/osc-core/library.json`).
- `ports/raspberrypi/pico2/`: the firmware for the Raspberry Pi Pico 2 and Pico 2 W, built
  with PlatformIO on the Arduino-Pico core, the OSC core again a library;
  the Wi-Fi parts (`src/wifi/`) only in the Pico 2 W's build.

## Tests and simulator on the host

Needs CMake and a C++17 compiler. The test vectors come from the
[OSRP specification](https://github.com/element54/osrp), a Git submodule at
`osrp/`: clone with `--recurse-submodules`, or run
`git submodule update --init` in a clone made without.

```sh
cmake -S host -B build/osc-host
cmake --build build/osc-host
ctest --test-dir build/osc-host --output-on-failure
```

`build/osc-host/osc_sim [port]` runs the core on TCP port 7350 (or the one
given) with simulated pins (those an ESP32-C3 offers a track). Type
`p <pin>` for a car passing (the pin low for 3 ms), `l <pin>` and
`h <pin>` to set a pin low or high, `q` to quit; outputs the host switches
are printed. Point a SlotPilot track profile at it:

```json
"controller": {"kind": "osrp_tcp", "host": "127.0.0.1"}
```

[SlotPilot](https://github.com/element54/slotpilot)'s connector has a test
against it, run by hand in a SlotPilot checkout:
`OSRP_SIM=127.0.0.1:7350 cargo test -p slotpilot-cc-osrp -- --ignored`
with the simulator running and cars passing pin 4. The specification and its
test vectors are what both sides must meet; this test is only a check.

## Building and flashing

Needs [ESP-IDF](https://docs.espressif.com/projects/esp-idf/) 6.1 or
newer. The mDNS component is fetched from the ESP Component Registry on the
first build (`dependencies.lock.<target>`, one per chip, pins its version).

```sh
. $IDF_PATH/export.sh
cd ports/espressif/esp32
idf.py set-target esp32c3     # once; esp32s3 for an ESP32-S3
idf.py build
idf.py -p /dev/ttyACM0 flash  # the chip's own USB port
```

Changing the chip means a new `set-target` (it starts the build afresh).
CI builds both in Espressif's `espressif/idf` image and keeps the binaries as
an artifact.

USB Serial/JTAG speaks only OSRP: the firmware has no console. Its log
messages (warnings and errors, and a few of its own) reach the host as OSRP
log lines; the ROM's boot messages are not OSRP lines and hosts drop them.

## Wi-Fi setup

Without a network stored, or when it cannot join for 20 s, the controller
opens an open access point of its own, `OSC-<last four digits of the uid>`.
Join it and open http://192.168.4.1/ to enter the network's name and
password; the controller restarts and joins it, and the access point is
gone. Holding the BOOT button (GPIO 9 on the C3, GPIO 0 on the S3) for 5 seconds
forgets the network, and the Bluetooth bonds with it (see below).

Once joined, it is `osrp-<uid>.local`, listens on TCP port 7350 and
announces itself by mDNS (`_osrp._tcp`) as `OSRP <name>`, or `OSRP <uid>`
while it has no name, so SlotPilot finds it by its uid.
A host on USB and one on TCP do not share the device: a new TCP connection
takes over, and so does a host on USB that says `HELLO`; while no host is
there, any line takes the device.

## Bluetooth LE

The ESP32-C3, the ESP32-S3 and the Pico 2 W speak OSRP over Bluetooth LE
as well, with Wi-Fi on at the same time. The controller advertises the
OSRP service (`e851b854-500b-458e-b8c2-f2f49bc8574d`) under the name
`OSRP <name>`, or `OSRP <uid>` while it has no name; one host connects at
a time.

**Pairing.** The OSRP characteristics need an encrypted link, so a host
pairs with the controller once and is bonded (the controller keeps the
keys: in NVS on the ESP32, in the reserved flash area on the Pico 2 W,
where flashing new firmware leaves them). The controller has no display
or keys, so pairing is "Just Works" and cannot tell its owner from a
stranger; it therefore lets a host pair only

- while no host is bonded yet: the first host pairs without more ado;
- for **two minutes after a short press** of the BOOT button (BOOTSEL on
  the Pico 2 W): for a second host, or one that lost its bond.

Otherwise a pairing request is refused. Most systems ask to pair when the
host first subscribes to the controller's characteristic.

**Forgetting the bonds.** Holding the button for 5 seconds forgets every
bonded host together with the Wi-Fi network, and restarts; the next host
then pairs freely. Remove the controller from the host's Bluetooth
devices too, or it keeps trying its old keys.

**The host's side.** The host subscribes to the characteristic from the
device (`c8fb700f-9b9b-4979-a065-a26059653a9d`, notify) and writes lines to
the one to the device (`9c590e76-ae06-46bb-93cc-816239508219`, write
without response); both are byte streams, lines split into pieces of the
negotiated MTU (the controller asks for 247) and joined at the line end.
Subscribing counts as a new connection: like a new TCP connection, it
takes the device from a host on USB or TCP. What a host writes before it
subscribed is dropped, and a connection that has not subscribed within 30
seconds is ended.

On the Pico 2 W, Bluetooth shares core 0 with Wi-Fi, and trying to join
the stored network blocks that core for up to 20 seconds; so while a
Bluetooth host is connected, the controller does not try the network
again.

## Pins

OSRP numbers pins by their GPIO number. Each is offered as input (with
pull-up or pull-down) or output.

**ESP32-C3:** GPIO 1, 3, 4, 5, 6, 7, 10, 20 and 21. Not offered: GPIO 0
(OSRP has no pin 0), 2 and 8 (strapping pins; many boards have an LED on 8),
9 (the BOOT button, see above), 11 (flash supply), 12–17 (flash), 18 and 19
(USB). GPIO 20 and 21 are the UART pins, free because the firmware has no
console.

**ESP32-S3:** GPIO 1, 2, 4–18, 21, 39–42 and 47. Not offered: GPIO 0 (OSRP
has no pin 0; also the BOOT button, see above), 3, 45 and 46 (strapping
pins), 19 and 20 (USB), 26–32 (flash), 33–37 (octal flash or PSRAM on many
modules), 38 and 48 (the RGB LED of DevKitC-1 boards), 43 and 44 (UART0:
the DevKitC-1's USB-UART bridge is wired to them, and the ROM prints its
boot messages on 43 while the chip starts). Modules with 1.8 V flash (e.g.
N16R16VA) run GPIO 47 at 1.8 V.

**Waveshare ESP32-S3-ETH-8DI-8RO and ESP32-S3-POE-ETH-8DI-8RO** (the same
pins; module ESP32-S3-WROOM-1U-N16R8): built with

```sh
idf.py -D SDKCONFIG_DEFAULTS="sdkconfig.defaults;boards/waveshare-eth-8di-8ro.defaults" \
  set-target esp32s3 build
```

it offers its digital inputs DI1–DI8 as pins 4–11 (inputs only, with
pull-up; an energised input reads `L`, so wire them active low) and its
relays 1–8 as pins 49–56 (outputs only, `H` = relay on), which sit on a
TCA9554 I/O expander on I2C. A link from an input to a relay therefore
switches within a fraction of a millisecond rather than microseconds.
Every other GPIO belongs to the board (Ethernet, RS485, LED, clock,
buzzer, SD card). Ethernet is not used yet: the board joins Wi-Fi like any
other.

## Arduino Due

Needs [PlatformIO](https://platformio.org/) (it fetches the toolchain and
the Arduino core on the first build):

```sh
cd ports/arduino/due
pio run                                       # build
pio run -t upload --upload-port /dev/ttyACM0  # flash
```

The Due has two USB ports, and each has a job:

- **Programming port** (next to the power jack): only for flashing, with
  `bossac` through `pio run -t upload`. Opening it resets the Due, so it
  carries no OSRP.
- **Native USB port**: OSRP. Opening it does not reset the board, so a host
  that lost the connection for a moment carries on where it was. The
  firmware itself provides the port, so it is gone while the Due
  restarts. Point SlotPilot's `osrp_serial` at this port.

Flashing erases the whole flash, and with it the configuration and name
stored there; the host sends the configuration again when it next
connects.

**Pins:** OSRP numbers them as the Arduino does and names them so: D2–D53,
and A0–A11 as 54–65. Each is offered as input (with pull-up; the chip has
no pull-downs) or output. Not offered: D0 and D1 (the programming port's
serial line), DAC0 and DAC1, CANRX and CANTX.

- The Due runs at **3.3 V and its pins are not 5 V tolerant**: a sensor or
  button must not put more than 3.3 V on a pin.
- A pin drives only a few milliamps: switch relays through a driver or a
  relay module made for 3.3 V logic.
- D13 carries the on-board LED; D20 and D21 (SDA, SCL) have 1.5 kΩ
  pull-ups to 3.3 V on the board.

## Raspberry Pi Pico 2 and Pico 2 W

Needs [PlatformIO](https://platformio.org/). `platformio.ini` pins Max
Gerhardt's `raspberrypi` platform, which carries the
[Arduino-Pico](https://github.com/earlephilhower/arduino-pico) core, and
the core's release 6.0.0; PlatformIO fetches both, and the toolchain, on the
first build. Two environments: `pico2` (USB only) and `pico2w` (USB and
Wi-Fi).

```sh
cd ports/raspberrypi/pico2
pio run                    # build both
pio run -e pico2w -t upload  # flash a Pico 2 W over USB (pico2 for a Pico 2)
```

Uploading over USB works while OSC runs (PlatformIO restarts the board
into its boot loader through the USB port). Or flash by hand: hold the BOOTSEL button while plugging
the board in, and copy `.pio/build/pico2w/firmware.uf2` (or `pico2/…`) to
the drive that appears; CI keeps both UF2 files as artifacts. The Pico 2
firmware also runs on a Pico 2 W, without Wi-Fi.

OSRP runs on the USB port (a CDC serial port; the baud rate is ignored).
Do not open it at 1200 baud: that is the signal to restart into the boot
loader for an upload.

The configuration and name live in a 32 KB area of flash that the firmware
never reaches; flashing new firmware, by upload or UF2 file, leaves them
(and the Wi-Fi settings and Bluetooth bonds) alone.

**Wi-Fi (Pico 2 W):** the same as on the ESP32 (see Wi-Fi setup above):
without a network stored, or when it cannot join for 20 s, it opens the
open access point `OSC-<last four digits of the uid>` with the page at
http://192.168.4.1/; it tries the stored network again every 30 s while
nobody is on that page. Holding the **BOOTSEL** button for 5 seconds
forgets the network (and the Bluetooth bonds); a short press lets a
Bluetooth host pair (see Bluetooth LE above). Once joined it is `osrp-<uid>.local`, listens on TCP
port 7350 and announces itself by mDNS (`_osrp._tcp`). A host on USB and
one on TCP do not share the device, as on the ESP32.

**Pins:** OSRP numbers them by GPIO and names them as printed on the
board: GP1–GP22 and GP26–GP28. Each is offered as input (with pull-up) or
output. Not offered: GP0 (OSRP has no pin 0), and GP23–GP25 and GP29,
which are not on the board's pins (on the Pico 2 the power supply's mode,
VBUS sense, the LED and VSYS sense; on the Pico 2 W the Wi-Fi chip, which
also drives the LED).

- No pull-downs: on the RP2350 an input with its internal pull-down on can
  stay high once driven high (erratum RP2350-E9). An input that needs one
  gets a resistor of 8.2 kΩ or less to ground.
- The Pico runs at **3.3 V**: its pins stand 5 V only while the board has
  power, so a sensor or button should not put more than 3.3 V on a pin.
- A pin drives a few milliamps: switch relays through a driver or a relay
  module made for 3.3 V logic.
- GP26–GP28 are the analog inputs; OSRP uses them as digital pins.
