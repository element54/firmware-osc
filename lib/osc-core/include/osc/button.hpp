// SPDX-License-Identifier: MIT
//
// The gestures of a board's one button (BOOT on an ESP32, BOOTSEL on a
// Pico), polled: a press, which counts as soon as it is no bounce, without
// waiting for the release (an action at the device counts when it begins,
// OSRP section 4.6), and holding it for 5 s, which counts on top of that
// press, at once, again without waiting for the release. The release
// counts for nothing.

#pragma once

#include "osc/device.hpp"

namespace osc {

class Button {
 public:
  enum class Gesture : uint8_t { None, Press, Long };

  /// Down this long, a press is no bounce: it counts.
  static constexpr Micros kPress = 50'000;
  static constexpr Micros kLongPress = 5'000'000;

  /// `pressed_at_start`: the button is already down when the firmware
  /// starts; that press counts for nothing.
  explicit Button(bool pressed_at_start = false) : ignore_(pressed_at_start) {}

  /// The button's state now; the gesture it completes, if any: `Press`
  /// once per press, then `Long` once if it is held 5 s (at a later call,
  /// should both be due at once).
  Gesture update(bool pressed, Micros now) {
    if (ignore_) {
      if (!pressed) ignore_ = false;
      return Gesture::None;
    }
    if (!pressed) {
      down_ = false;
      return Gesture::None;
    }
    if (!down_) {
      down_ = true;
      counted_ = false;
      held_long_ = false;
      since_ = now;
      return Gesture::None;
    }
    if (!counted_) {
      if (now - since_ < kPress) return Gesture::None;
      counted_ = true;
      return Gesture::Press;
    }
    if (!held_long_ && now - since_ >= kLongPress) {
      held_long_ = true;
      return Gesture::Long;
    }
    return Gesture::None;
  }

 private:
  bool ignore_;
  bool down_ = false;
  bool counted_ = false;
  bool held_long_ = false;
  Micros since_ = 0;
};

}  // namespace osc
