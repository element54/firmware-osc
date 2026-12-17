# Inputs, outputs and chaos buttons

## ESP32: restarts and the outputs

Before every restart the firmware makes itself (`RESTART`, `UPDATE APPLY`,
the button, the setup page), and on a panic (the watchdog above, a crash)
before the chip restarts, it lets go of the outputs: a restart resets
the processor, not the pins or the Waveshare board's relay expander, so
they would otherwise keep their level until the firmware is up again.
The chip's own pins then float, and on the Waveshare board the relays go
off, as at power-up. On a panic this is best effort on the Waveshare
board: the firmware writes the expander by hand on the I2C pins (a few
milliseconds at most, each write tried three times), but a bus or
expander that does not answer, which may be why the firmware hung, keeps
the relays at their level until the firmware is up again and lets them
go at its start.

A pin the controller lets go of (left out of a new configuration, or at
a restart) is an input without pull-up or pull-down, as after a reset.

## ESP32: the watchdog

The ESP-IDF task watchdog watches the task that runs OSRP: if it hangs
for 5 seconds, the chip restarts (and starts with the track power off,
[own operation](../using/own-operation.md)). That task is what
switches the outputs, so until the watchdog fires they keep their level
and chaos inputs do nothing: a hang can leave the track power on for up
to 5 seconds. The restart is a panic, as after a crash; before it, the
firmware lets go of the outputs (below), with plain register writes
that need neither that task nor any driver.
