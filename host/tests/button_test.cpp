// SPDX-License-Identifier: GPL-3.0-or-later
//
// The gestures of a board's one button: a short press and holding it.

#include "check.hpp"
#include "osrp/button.hpp"

namespace {

using Gesture = osrp::Button::Gesture;
constexpr osrp::Micros kMs = 1000;

/// Polls `button` every 100 ms from `from` to `to` (exclusive) with the
/// button `pressed`; the gestures seen, one letter each (S, L).
std::string poll(osrp::Button& button, bool pressed, osrp::Micros from, osrp::Micros to) {
  std::string seen;
  for (osrp::Micros now = from; now < to; now += 100 * kMs) {
    switch (button.update(pressed, now)) {
      case Gesture::Short: seen += 'S'; break;
      case Gesture::Long: seen += 'L'; break;
      case Gesture::None: break;
    }
  }
  return seen;
}

}  // namespace

TEST(button_short_press_counts_when_released) {
  osrp::Button button;
  CHECK_EQ(poll(button, false, 0, 1000 * kMs), std::string(""));
  CHECK_EQ(poll(button, true, 1000 * kMs, 1300 * kMs), std::string(""));
  CHECK_EQ(poll(button, false, 1300 * kMs, 2000 * kMs), std::string("S"));
}

TEST(button_holding_counts_once_and_its_release_does_not) {
  osrp::Button button;
  CHECK_EQ(poll(button, true, 0, 4900 * kMs), std::string(""));
  CHECK_EQ(poll(button, true, 4900 * kMs, 9000 * kMs), std::string("L"));
  CHECK_EQ(poll(button, false, 9000 * kMs, 9500 * kMs), std::string(""));
}

TEST(button_holding_counts_at_five_seconds_exactly) {
  osrp::Button button;
  CHECK(button.update(true, 10 * kMs) == Gesture::None);
  CHECK(button.update(true, 5009 * kMs) == Gesture::None);
  CHECK(button.update(true, 5010 * kMs) == Gesture::Long);
}

TEST(button_ignores_a_bounce_shorter_than_a_press) {
  osrp::Button button;
  CHECK(button.update(true, 0) == Gesture::None);
  CHECK(button.update(false, osrp::Button::kShortPress - 1) == Gesture::None);
  CHECK(button.update(true, 100 * kMs) == Gesture::None);
  CHECK(button.update(false, 100 * kMs + osrp::Button::kShortPress) == Gesture::Short);
}

TEST(button_held_at_power_up_is_no_gesture) {
  // A button already down when the firmware starts (e.g. BOOT held to
  // reach the boot loader) counts only once it has been let go.
  osrp::Button button(true);
  CHECK_EQ(poll(button, true, 0, 9000 * kMs), std::string(""));
  CHECK_EQ(poll(button, false, 9000 * kMs, 9500 * kMs), std::string(""));
  CHECK_EQ(poll(button, true, 9500 * kMs, 9800 * kMs), std::string(""));
  CHECK_EQ(poll(button, false, 9800 * kMs, 10000 * kMs), std::string("S"));
}
