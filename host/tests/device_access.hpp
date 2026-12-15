// SPDX-License-Identifier: GPL-3.0-or-later
//
// What the host tests look at inside `osc::Device`, and the own operation
// driving a pin as a firmware would (`@own` of the session vectors).

#pragma once

#include <cstdint>

#include "osc/device.hpp"

namespace osc {

struct DeviceTestAccess {
  static uint32_t last_seq(const Device& d) { return d.last_seq_; }
  static uint32_t acked(const Device& d) { return d.acked_; }
  static uint32_t sent_upto(const Device& d) { return d.sent_upto_; }
  static bool events_on(const Device& d) { return d.events_on_; }
  static bool pausing(const Device& d) { return d.pausing(); }
  /// The newest event the device still holds, 0 for none.
  static uint32_t newest_held(const Device& d) {
    return d.buffer_.empty() ? 0 : d.buffer_.back().seq;
  }
  /// The own operation drives `pin` at `level`, as track power: an output
  /// of its configuration whose `off` is the other level.
  static void own(Device& d, uint8_t pin, Level level) {
    const Level off = level == Level::High ? Level::Low : Level::High;
    d.config_.outputs.push_back(Device::Output{pin, off, false, level});
    d.hardware_.make_output(pin, level);
    d.index_outputs();
    d.own_on_ = true;
  }
};

}  // namespace osc
