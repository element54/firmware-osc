# Inputs, outputs and chaos buttons

What happens to the outputs when the ESP32 firmware hangs or restarts.
How chaos buttons switch the track power is on [own
operation](own-operation.md).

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
