// SPDX-License-Identifier: GPL-3.0-or-later

#include "osc/keep.hpp"

namespace osc {

bool KeepRule::update(const Device& device, Micros now) {
  if (kept_) return true;
  if (!started_) {
    // What happened before the rule looked counts for nothing.
    started_ = true;
    strikes_ = device.watchdog_strikes();
    byes_ = device.byes();
  }
  if (device.byes() != byes_) {
    byes_ = device.byes();
    // A session ended cleanly after a host worked with this firmware for a
    // while; a BYE soon after HELLO only starts the count anew.
    if (counting_ && now - since_ >= kByeAfter) {
      kept_ = true;
      return true;
    }
    counting_ = false;
    return false;
  }
  const bool struck = device.watchdog_strikes() != strikes_;
  strikes_ = device.watchdog_strikes();
  if (struck || !device.in_touch(now)) {
    counting_ = false;
    return false;
  }
  if (!counting_) {
    counting_ = true;
    since_ = now;
  } else if (now - since_ >= kHeldFor) {
    kept_ = true;
  }
  return kept_;
}

}  // namespace osc
