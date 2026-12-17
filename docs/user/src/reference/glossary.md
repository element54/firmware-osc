# Glossary

The terms this handbook uses, in alphabetical order, each with a link to
the page that explains it.

**Active connection**
: The one connection a controller listens to: the one of the newest
  valid `HELLO`, over USB, TCP or Bluetooth LE. On any other connection
  the controller answers `HELLO` only. See [one host at a
  time](../using/wifi.md#one-host-at-a-time).

**Bond, bonding**
: The keys a host and the controller keep after pairing over Bluetooth
  LE, so that the host connects again without pairing. Holding the
  board's button for 5 seconds forgets every bond. See [Bluetooth
  LE](../using/bluetooth.md#pairing).

**BOOT, BOOTSEL**
: The board's button that OSC uses: BOOT on ESP32 boards (GPIO 9 on the
  ESP32-C3, GPIO 0 on the ESP32-S3), BOOTSEL on the Pico 2 and Pico 2 W.
  A press is an action at the controller and, on boards with Bluetooth
  LE, opens the pairing window; on boards with radios, held 5 seconds it
  sets the radio settings (on the Waveshare board also the Ethernet
  settings) back to their defaults, forgets the bonds and restarts. Held
  while the board starts, it starts the chip's own bootloader for
  flashing instead. The
  Arduino Due has none. See [the board's button and
  settings](../using/button-and-settings.md).

**BOOTSEL drive**
: The USB drive a Pico 2 shows when it starts with BOOTSEL held down. A
  `.uf2` file copied to it is flashed. See [Raspberry Pi Pico 2 and Pico
  2 W](../getting-started/pico2.md#3-flash-it).

**Chaos input, chaos button**
: An input the host configured with `chaos=H` or `chaos=L`: when it
  fires, the controller itself switches every output off but those
  marked `chaos=0`, without waiting for the host. Without a host, in the
  own operation, it switches the track power off and on. See [own
  operation](../using/own-operation.md).

**Configuration**
: What a host tells the controller about its pins: inputs, outputs,
  their `off` levels and the chaos inputs, ended by `CFG END`. The
  controller stores the latest one for the own operation. See [own
  operation](../using/own-operation.md#what-it-does).

**Host**
: The software that talks to the controller over OSRP, such as
  [SlotPilot](https://github.com/element54/slotpilot). See [connecting a
  host](../using/connecting-a-host.md).

**Host operation**
: While a host's configuration is in force: the outputs do what the host
  says, and chaos inputs only switch them off. It ends with `BYE`, or
  with an action at the controller while no host is connected. See [own
  operation](../using/own-operation.md#a-host-and-the-own-operation).

**Image mark**
: 48 bytes in every firmware image of OSC that name its board and
  version, so that a host and the controller can check an update image
  before using it. See [the image mark](../using/update.md#the-image-mark).

**`KEPT`**
: The event a controller sends when it has kept a new firmware after an
  update; from then on `HELLO` reports `trial=0`. See [keeping the new
  firmware](../using/update.md#keeping-the-new-firmware).

**Link-local address**
: An address 169.254.x.x the controller takes over Ethernet when no DHCP
  server answers, so that a cable straight to a computer works. See
  [Ethernet](../using/ethernet.md).

**mDNS**
: How the controller announces itself on the network (`_osrp._tcp`, host
  name `osrp-<uid>.local`), so that a host finds it by its uid. See
  [Wi-Fi setup](../using/wifi.md).

**Native USB port, programming port**
: The Arduino Due's two USB ports: OSRP runs on the native one, flashing
  goes through the programming one. See [Arduino
  Due](../getting-started/arduino-due.md#the-two-usb-ports).

**OSRP**
: The Open Slot Racing Protocol, the open protocol between race software
  and the controller at the track, which OSC speaks. Its specification is
  at [github.com/element54/osrp](https://github.com/element54/osrp).

**Own operation**
: The controller running the track without a host, with the
  configuration a host set last: track power on at power-up, the chaos
  buttons switch it off and on. See [own
  operation](../using/own-operation.md).

**Pairing window**
: The two minutes after a press of the board's button in which a further
  host may pair over Bluetooth LE. See [Bluetooth
  LE](../using/bluetooth.md#pairing).

**Partition table, `install.uf2`**
: On the Pico 2 and Pico 2 W, the table that splits the flash into the
  two partitions A and B a firmware update needs; `install.uf2` writes it
  once per board. See [Raspberry Pi Pico 2 and Pico 2
  W](../getting-started/pico2.md#3-flash-it).

**Radios**
: Wi-Fi and Bluetooth LE. The setting `radios` says which may run; while
  a connection is active, the controller switches off those it does not
  use. See [one host at a time](../using/wifi.md#one-host-at-a-time).

**Release files**
: The firmware files of a release, named `osc-<version>-<board>…`. See
  [release files](release-files.md).

**Rollback**
: A new firmware that is not kept falls back to the firmware before it
  at the next restart. See [firmware update](../using/update.md).

**Settings**
: Values a host reads with `SETTINGS` and changes with `SET`, such as the
  Wi-Fi network; the ESP32 boards and the Pico 2 W have them. See
  [connecting a host](../using/connecting-a-host.md#esp32-c3-and-esp32-s3).

**Setup access point, setup page**
: The open Wi-Fi network `OSC-<last four digits of the uid>` a controller
  opens while no Wi-Fi network is set, and the page at
  http://192.168.4.1/ on it where you enter your network. See [Wi-Fi
  setup](../using/wifi.md).

**Track power**
: In the own operation, every configured output not marked `chaos=0`;
  "on" is the level opposite to the output's `off` level. See [own
  operation](../using/own-operation.md#what-it-does).

**Trial, `trial=1`**
: A new firmware after an update runs on trial until it is kept
  (`KEPT`): `HELLO` reports `trial=1`, any restart starts the old
  firmware again and a further update is refused. See [keeping the new
  firmware](../using/update.md#keeping-the-new-firmware).

**uid**
: The controller's fixed id, as `HELLO` reports it: the MAC address on
  the ESP32 boards, the chip's unique id on the Pico 2 and the Due. A host
  finds a controller by it. See [connecting a
  host](../using/connecting-a-host.md).

**USB Serial/JTAG**
: The ESP32-C3's and ESP32-S3's own USB port, on which OSC speaks OSRP.
  See [ESP32-C3 and ESP32-S3](../getting-started/esp32.md).
