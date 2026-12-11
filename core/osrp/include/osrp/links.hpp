// SPDX-License-Identifier: GPL-3.0-or-later
//
// The links a host may reach the device over (e.g. USB and TCP), one host
// at a time. The link a session runs on is the active one: what the device
// sends goes there only. Another link takes over
//
// - when a connection begins on it (`opened`, e.g. a TCP client), or
// - with a valid HELLO; anything else from it is noise and dropped.
//
// A line on any link takes the device while no link is active. Links are
// numbered by the firmware, from 1.

#pragma once

#include <cstdint>
#include <string_view>

#include "osrp/device.hpp"

namespace osrp {

class Links {
 public:
  using Link = uint8_t;
  static constexpr Link kNone = 0;

  explicit Links(Device& device) : device_(device) {}

  /// A connection began on `link`: its host takes over.
  void opened(Link link, Micros now);
  /// The connection on `link` ended (or its host is gone, e.g. the USB
  /// cable); ends the session if it ran there.
  void closed(Link link, Micros now);
  /// A line from `link`, without its line end.
  void receive(Link link, std::string_view text, Micros now);

  /// Where to send what `Device::take_output` gives, `kNone` for nowhere.
  Link active() const { return active_; }

 private:
  void switch_to(Link link, Micros now);

  Device& device_;
  Link active_ = kNone;
};

}  // namespace osrp
