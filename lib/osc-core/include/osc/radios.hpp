// SPDX-License-Identifier: GPL-3.0-or-later
//
// Which radios a port keeps on. Section 3 of the OSRP specification lets a
// device switch off its other transports while a session runs, so that
// nobody else reaches it to stop a race; OSC does so:
//
// - a session over USB (serial) switches Wi-Fi and Bluetooth LE off,
// - one over TCP (Wi-Fi) switches Bluetooth LE off,
// - one over Bluetooth LE switches Wi-Fi off,
//
// and 30 s after the session ends (BYE, or expiry 60 s after its host's
// last line) they come back, so that the same host can come back over USB
// without a race. A broken connection does not end the session: its host
// resumes it over the radio still on. USB is never off. The setting
// `radios` (osc/settings.hpp) is a fixed limit on top. The port asks
// after each round with `Device::holder()` and switches its radios to
// match.

#pragma once

#include <optional>
#include <string_view>

#include "osc/device.hpp"

namespace osc {

struct Radios {
  bool wifi = true;
  bool ble = true;
};

/// The radios a value of the setting `radios` allows, e.g. `wifi,ble`.
Radios allowed_radios(std::string_view value);

class RadioPlan {
 public:
  static constexpr Micros kBackAfter = 30'000'000;

  /// The radios to have on now, of those `allowed`, while `holder`
  /// (`Device::holder()`: the session's transport, if any) holds it.
  Radios update(Radios allowed, std::optional<Transport> holder, Micros now);

 private:
  std::optional<Transport> last_;
  bool holding_ = false;
  Micros ended_at_ = 0;
};

}  // namespace osc
