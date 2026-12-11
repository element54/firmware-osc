// SPDX-License-Identifier: GPL-3.0-or-later
//
// The gestures of a board's one button (BOOT on an ESP32, BOOTSEL on a
// Pico), polled: a short press, released within 5 s, and holding it for
// 5 s, which counts at once, without waiting for the release.

#pragma once

#include "osrp/device.hpp"

namespace osrp {

class Button {
 public:
  enum class Gesture : uint8_t { None, Short, Long };

  /// Held this long, a press is no bounce.
  static constexpr Micros kShortPress = 50'000;
  static constexpr Micros kLongPress = 5'000'000;

  /// `pressed_at_start`: the button is already down when the firmware
  /// starts; that press counts for nothing.
  explicit Button(bool pressed_at_start = false) : ignore_(pressed_at_start) {}

  /// The button's state now; the gesture it completes, if any.
  Gesture update(bool pressed, Micros now) {
    if (ignore_) {
      if (!pressed) ignore_ = false;
      return Gesture::None;
    }
    if (pressed && !down_) {
      down_ = true;
      held_long_ = false;
      since_ = now;
      return Gesture::None;
    }
    if (pressed) {
      if (!held_long_ && now - since_ >= kLongPress) {
        held_long_ = true;
        return Gesture::Long;
      }
      return Gesture::None;
    }
    if (!down_) return Gesture::None;
    down_ = false;
    if (held_long_ || now - since_ < kShortPress) return Gesture::None;
    return Gesture::Short;
  }

 private:
  bool ignore_;
  bool down_ = false;
  bool held_long_ = false;
  Micros since_ = 0;
};

}  // namespace osrp
