// SPDX-License-Identifier: MIT
//
// The gestures of a board's one button: a press, which counts at once, and
// holding it.

#include "check.hpp"
#include "osc/button.hpp"

namespace {

using Gesture = osc::Button::Gesture;
constexpr osc::Micros kMs = 1000;

/// Polls `button` every 100 ms from `from` to `to` (exclusive) with the
/// button `pressed`; the gestures seen, one letter each (P, L).
std::string poll(osc::Button& button, bool pressed, osc::Micros from, osc::Micros to) {
  std::string seen;
  for (osc::Micros now = from; now < to; now += 100 * kMs) {
    switch (button.update(pressed, now)) {
      case Gesture::Press: seen += 'P'; break;
      case Gesture::Long: seen += 'L'; break;
      case Gesture::None: break;
    }
  }
  return seen;
}

}  // namespace

TEST(button_press_counts_when_pressed_not_when_released) {
  // An action counts at the press (OSRP section 4.6): a HELLO between
  // press and release must not change what it does.
  osc::Button button;
  CHECK_EQ(poll(button, false, 0, 1000 * kMs), std::string(""));
  CHECK_EQ(poll(button, true, 1000 * kMs, 1300 * kMs), std::string("P"));
  CHECK_EQ(poll(button, false, 1300 * kMs, 2000 * kMs), std::string(""));
}

TEST(button_press_counts_once_its_debounce_time_has_passed) {
  osc::Button button;
  CHECK(button.update(true, 10 * kMs) == Gesture::None);
  CHECK(button.update(true, 10 * kMs + osc::Button::kPress - 1) == Gesture::None);
  CHECK(button.update(true, 10 * kMs + osc::Button::kPress) == Gesture::Press);
  CHECK(button.update(true, 200 * kMs) == Gesture::None);
}

TEST(button_holding_counts_as_a_press_then_once_as_held) {
  osc::Button button;
  CHECK_EQ(poll(button, true, 0, 4900 * kMs), std::string("P"));
  CHECK_EQ(poll(button, true, 4900 * kMs, 9000 * kMs), std::string("L"));
  CHECK_EQ(poll(button, false, 9000 * kMs, 9500 * kMs), std::string(""));
}

TEST(button_holding_counts_at_five_seconds_exactly) {
  osc::Button button;
  CHECK(button.update(true, 10 * kMs) == Gesture::None);
  CHECK(button.update(true, 100 * kMs) == Gesture::Press);
  CHECK(button.update(true, 5009 * kMs) == Gesture::None);
  CHECK(button.update(true, 5010 * kMs) == Gesture::Long);
}

TEST(button_held_five_seconds_between_two_polls_is_a_press_and_held) {
  // Polled seldom (the poller was busy): the press comes first, the hold
  // at the next poll.
  osc::Button button;
  CHECK(button.update(true, 0) == Gesture::None);
  CHECK(button.update(true, 6000 * kMs) == Gesture::Press);
  CHECK(button.update(true, 6050 * kMs) == Gesture::Long);
}

TEST(button_ignores_a_bounce_shorter_than_a_press) {
  osc::Button button;
  CHECK(button.update(true, 0) == Gesture::None);
  CHECK(button.update(false, osc::Button::kPress - 1) == Gesture::None);
  CHECK(button.update(true, 100 * kMs) == Gesture::None);
  CHECK(button.update(true, 100 * kMs + osc::Button::kPress) == Gesture::Press);
  CHECK(button.update(false, 200 * kMs) == Gesture::None);
}

TEST(button_held_at_power_up_is_no_gesture) {
  // A button already down when the firmware starts (e.g. BOOT held to
  // reach the boot loader) counts only once it has been let go.
  osc::Button button(true);
  CHECK_EQ(poll(button, true, 0, 9000 * kMs), std::string(""));
  CHECK_EQ(poll(button, false, 9000 * kMs, 9500 * kMs), std::string(""));
  CHECK_EQ(poll(button, true, 9500 * kMs, 9800 * kMs), std::string("P"));
  CHECK_EQ(poll(button, false, 9800 * kMs, 10000 * kMs), std::string(""));
}
