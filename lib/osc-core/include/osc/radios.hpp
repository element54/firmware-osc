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
//
// A port with Ethernet says which link the session runs over (TCP is either
// Ethernet or Wi-Fi) and how the cable is (`Cable`). Ethernet is never off
// either, and a session over it switches both radios off. Beside it, Wi-Fi
// (with its setup access point) is off while the board has an address over
// the cable:
//
// - at start, Wi-Fi waits `kCableWithin` for a cable, and with one
//   `kAddressWithin` for an address;
// - when the address is gone, it comes back after `kCableWithin`, or after
//   the same wait for an address if the cable is back by then;
// - Wi-Fi once on goes off only when the cable has an address, and never
//   under a session over Wi-Fi, but once that has ended (`kWifiLinger`
//   later, so that the answer to `BYE` goes out).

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

/// What a connection runs over, for a port that tells TCP over Ethernet
/// from TCP over Wi-Fi.
enum class Medium : uint8_t { Usb, Ethernet, Wifi, Ble };

/// The Ethernet cable, as the port sees it.
struct Cable {
  /// The board has an Ethernet chip that works.
  bool present;
  /// The cable is in.
  bool link;
  /// The board has an address over it (DHCP, fixed or link-local).
  bool address;
};

class RadioPlan {
 public:
  static constexpr Micros kBackAfter = 30'000'000;
  static constexpr Micros kCableWithin = 5'000'000;
  static constexpr Micros kAddressWithin = 12'000'000;
  static constexpr Micros kWifiLinger = 1'000'000;

  /// The radios to have on now, of those `allowed`, while `holder`
  /// (`Device::holder()`: the session's transport, if any) holds it.
  Radios update(Radios allowed, std::optional<Transport> holder, Micros now);
  /// The same for a port with Ethernet.
  Radios update(Radios allowed, std::optional<Medium> holder, Micros now, Cable cable);

 private:
  /// The radios the session leaves on.
  Radios beside_session(Radios allowed, std::optional<Medium> holder, Micros now);
  /// Whether Wi-Fi may be on beside the cable.
  bool beside_cable(Cable cable, bool wifi_session, Micros now);

  std::optional<Medium> last_;
  bool holding_ = false;
  Micros ended_at_ = 0;

  bool started_ = false;
  Cable cable_{false, false, false};
  /// When the plan started, the cable was pulled or the address lost last.
  Micros without_since_ = 0;
  /// When the cable was last plugged in.
  Micros link_since_ = 0;
  bool wifi_beside_ = false;
  /// When a session over Wi-Fi was last seen, if any kept Wi-Fi on.
  std::optional<Micros> wifi_session_at_;
};

}  // namespace osc
