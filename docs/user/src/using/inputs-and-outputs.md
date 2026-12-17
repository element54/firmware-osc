# Inputs, outputs and chaos buttons

Inputs report the track's sensors, chaos inputs cut the track power by
themselves, and outputs switch the track power, relays and lamps. A host
sets them up over OSRP; this page explains what each does, with and
without a host, and what happens to the outputs when the connection is
lost or the controller restarts.

## Inputs, chaos inputs and outputs

| Kind | What it is | For example |
| --- | --- | --- |
| Input | A pin the controller reads. Each change is reported to the host with the time of its first edge, in microseconds. | The sensors of an analog track |
| Chaos input | An input the host marked `chaos=H` or `chaos=L`. When it changes to that level it *fires*, and the controller switches the outputs off by itself. | Chaos buttons, the switches that stop a race |
| Output | A pin the controller drives `H` or `L`. Each has an `off` level, the level at which what it drives is off. | Track power, relays; lamps such as start lights (marked `chaos=0`) |

The controller itself knows nothing about lanes or laps: it reports
inputs and switches outputs, and the host makes a race of it.

## Which pins

Each board offers its own pins, numbered as OSRP gives them; a host asks
the controller for them (`PINS`). The pin pages list them and what to
mind when wiring:

- [ESP32-C3](../boards/esp32-c3.md)
- [ESP32-S3](../boards/esp32-s3.md)
- [Waveshare ESP32-S3-ETH-8DI-8RO](../boards/waveshare-eth-8di-8ro.md):
  eight inputs and eight relays, fixed by the board
- [Raspberry Pi Pico 2 and Pico 2 W](../boards/pico2.md)
- [Arduino Due](../boards/arduino-due.md)

## The configuration from the host

A host such as [SlotPilot](https://github.com/element54/slotpilot) tells
the controller which pins are inputs and which are outputs, over OSRP
(`CFG BEGIN` … `CFG END`). In SlotPilot you wire the pins in the track
profile ([wiring](https://element54.github.io/slotpilot/latest/race-control/track-profiles.html#wiring),
[chaos](https://element54.github.io/slotpilot/latest/race-control/track-profiles.html#chaos)),
and it sets the controller up when it connects ([what SlotPilot does with
the device](https://element54.github.io/slotpilot/latest/operations/hardware/osrp.html#what-slotpilot-does-with-the-device)).
What a host sets:

| For | The host sets | Default |
| --- | --- | --- |
| An input | `pull`: `up`, `down` or `none` (not every board has pull-downs, see its pin page) | `none` |
| An input | `debounce`: 0 to 1000000 µs ([below](#debouncing)) | 0 |
| An input | `chaos=H` or `chaos=L`: a chaos input, firing at that level | not a chaos input |
| An output | `off=H` or `off=L`: its off level | none, it is required |
| An output | `chaos=0`: chaos inputs leave it alone (a lamp) | switched off by chaos inputs |

- **As a whole.** The configuration comes into force at `CFG END`. If any
  line of it is wrong, the configuration before stays in force.
- **Pins left out** are not driven: the controller lets go of them, and a
  pin it lets go of is an input without pull-up or pull-down.
- **Kept for the own operation.** The controller stores the latest
  configuration in its flash and runs the track with it while no host
  has configured it ([own operation](own-operation.md#the-stored-configuration)).

> **Note:** The controller protects only what it is told. Configure every
> output that powers the track, and every button or switch that stops it
> as a chaos input.

### Debouncing

A sensor or button seldom switches cleanly: its contact bounces. With a
`debounce` time set:

- a change begins at its first edge;
- edges that come less than `debounce` after the one before belong to
  the same change;
- the change is reported once the input has stayed at its new level for
  the `debounce` time, with the time of its first edge;
- an input back at its old level before that is not reported.

A chaos input fires only once its change is reported, so its `debounce`
time also delays it.

### What the host gets

- While a host's configuration is in force, the controller keeps every
  change of an input as an event (`IN`) until the host has taken it in,
  also while no host is connected; it keeps at least 64.
- Without a host's configuration (in the own operation), changes are not
  reported.

## When a chaos input fires

What happens depends on whether a host's configuration is in force and a
host is connected:

| Situation | What the controller does |
| --- | --- |
| A host's configuration is in force, the host is connected | Switches every output off but those marked `chaos=0`, at once and without waiting for the host, and reports the change. While the chaos input stays at its level, the host cannot switch them on (`OUT` answers `ERR chaos`). Once it is released, only the host switches them on again. |
| A host's configuration is in force, no host is connected | Switches them off as above, and the press also ends the host's configuration: the controller goes back to its own operation with the track power off. The next press switches it on. |
| No host's configuration (own operation) | Toggles the track power: off when it is on, on when it is off ([own operation](own-operation.md#what-it-does)). |

- **Already pressed.** A chaos input that already stands at its level
  when a configuration comes into force switches the outputs off then.
- **On the Waveshare board** the relays sit on an I/O expander, so they
  switch within a fraction of a millisecond rather than microseconds
  ([the relays](../boards/waveshare-eth-8di-8ro.md#the-relays)).
- **On the Pico 2 and the Arduino Due** the controller stops for a moment
  while it writes its flash (storing a configuration, a firmware update).
  It reads every input again afterwards, so a chaos input pressed then
  acts a little late; a press that comes and goes within that pause is
  missed.

> **Note:** Over USB the controller seldom notices that a host crashed,
> so it still counts that host as connected: after a chaos input fired,
> the outputs stay off until a host switches them on or the controller
> restarts (e.g. switched off and on).

## Outputs when the connection is lost or the controller restarts

| What happens | The outputs |
| --- | --- |
| A new configuration comes into force | A pin that already was an output keeps its level; a new output starts at its `off` level; pins left out are let go of. |
| The host's connection breaks | Keep their levels, and the host's configuration stays in force until the host comes back, a chaos input fires or someone acts at the controller ([below](#ending-a-hosts-configuration-at-the-controller)). |
| The host says `BYE` | Go to their `off` level; the own operation comes back with the track power off. |
| The controller restarts, for whatever reason | The host's configuration is gone. The own operation starts with the stored configuration: the track power on after switching on (unless a chaos button is pressed then), off after any other start ([own operation](own-operation.md#what-it-does)). |

How each board treats its pins while it restarts, and its watchdog, are
in the sections below.

> **Warning:** A pin the controller lets go of is an input without pull,
> so wire outputs that hold the track power off while they are not
> driven (e.g. a resistor that holds a relay off; see [own
> operation](own-operation.md#wiring)).

### Ending a host's configuration at the controller

While no host is connected, a press on a chaos button or on the board's
button (BOOT on ESP32 boards, BOOTSEL on the Pico 2 and Pico 2 W; the
Arduino Due has none) ends the host's configuration: the outputs go off
and the own operation comes back with the track power off. The press
that ends it switches nothing on. Details: [own
operation](own-operation.md#when-the-hosts-configuration-ends).

## ESP32: the watchdog

The ESP-IDF task watchdog watches the task that runs OSRP. If it hangs
for 5 seconds, the chip restarts (and starts with the track power off,
[own operation](../using/own-operation.md)).

- That task is what switches the outputs, so until the watchdog fires
  they keep their level and chaos inputs do nothing.
- The restart is a panic, as after a crash. Before it, the firmware lets
  go of the outputs ([below](#esp32-restarts-and-the-outputs)), with
  plain register writes that need neither that task nor any driver.

> **Warning:** A hang can leave the track power on for up to 5 seconds.

## ESP32: restarts and the outputs

The firmware lets go of the outputs:

- before every restart it makes itself (`RESTART`, `UPDATE APPLY`, the
  button, the setup page);
- on a panic (the watchdog [above](#esp32-the-watchdog), a crash), before
  the chip restarts.

A restart resets the processor, not the pins or the Waveshare board's
relay expander, so they would otherwise keep their level until the
firmware is up again. After letting go:

- the chip's own pins float;
- on the Waveshare board the relays go off, as at power-up.

A pin the controller lets go of (left out of a new configuration, or at
a restart) is an input without pull-up or pull-down, as after a reset.

> **Note:** On a panic this is best effort on the Waveshare board. The
> firmware writes the expander by hand on the I2C pins (a few
> milliseconds at most, each write tried three times). A bus or expander
> that does not answer, which may be why the firmware hung, keeps the
> relays at their level until the firmware is up again and lets them go
> at its start.

## Pico 2 and Arduino Due: the watchdog

Both have a hardware watchdog of 1 second: if the firmware stops for
that long, it restarts the board, which then starts with the track power
off ([own operation](own-operation.md#what-it-does)).

## See also

- [Own operation without a host](own-operation.md): the track without a
  host, and when the track power comes on by itself.
- [Connecting a host](connecting-a-host.md): how a host reaches the
  controller.
- [Glossary](../reference/glossary.md): chaos input, configuration, host
  operation, track power and the other terms.
