# Host operation and own operation

What the device does while a host's configuration is in force, and on its own without a host. The code is in `lib/osc-core/src/device_io.cpp` ([core.md](core.md)); the user's view is in the handbook: [Own operation without a host](../user/src/using/own-operation.md).

## Host operation

Host operation (`host_operation()`) lasts while a host's configuration is in force (`CFG END id=`).

- **Chaos inputs** (`chaos=H|L`): while one stands, the device switches every output but `chaos=0` ones to `off`, and `OUT` is refused with `chaos`.
- **What ends it:** `BYE`, and an action at the device while no connection is active (`act(now)`, or a chaos input that fires).
- **When it ends:** outputs go to `off`, `cfg=none`.

## Own operation

Own operation is the rest of the time ([`docs/user/src/using/own-operation.md`](../user/src/using/own-operation.md)).

- **The stored configuration:** every `CFG END` whose stored form changed saves it as `own`.
- **Without a host** the device applies the stored configuration and drives outputs without `chaos=0` as track power (on = away from `off`).
- **Toggling:** each activation of a chaos input toggles the track power (`own_power()`).
- **Track power at start and after an end:**
  - at `Start::PowerUp` it is on, unless a chaos input stands at its level;
  - after `Start::Other`, `BYE` and an ending action it is off until the next activation.
- **Never configured,** the device drives nothing.
