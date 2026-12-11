// SPDX-License-Identifier: GPL-3.0-or-later
//
// Which radios a port keeps on: those the setting `radios` allows, less
// those a session on another transport switches off until 30 s after it
// ends.

#include "check.hpp"
#include "osc/radios.hpp"

using osc::Radios;
using osc::RadioPlan;
using osc::Transport;

namespace {
constexpr osc::Micros kSecond = 1'000'000;
}

TEST(radios_setting_names_the_radios_allowed) {
  CHECK(osc::allowed_radios("wifi,ble").wifi);
  CHECK(osc::allowed_radios("wifi,ble").ble);
  CHECK(osc::allowed_radios("ble").ble);
  CHECK(!osc::allowed_radios("ble").wifi);
  CHECK(!osc::allowed_radios("").wifi);
  CHECK(!osc::allowed_radios("").ble);
}

TEST(radios_stay_on_without_a_session) {
  RadioPlan plan;
  const Radios on = plan.update({true, true}, std::nullopt, 0);
  CHECK(on.wifi && on.ble);
  // The setting is a fixed limit.
  const Radios some = plan.update({false, true}, std::nullopt, kSecond);
  CHECK(!some.wifi && some.ble);
}

TEST(radios_go_off_while_another_transport_holds_the_session) {
  RadioPlan plan;
  Radios on = plan.update({true, true}, Transport::Serial, 0);
  CHECK(!on.wifi && !on.ble);
  on = plan.update({true, true}, Transport::Tcp, kSecond);
  CHECK(on.wifi && !on.ble);
  on = plan.update({true, true}, Transport::Ble, 2 * kSecond);
  CHECK(!on.wifi && on.ble);
}

TEST(radios_come_back_30_s_after_the_session_ends) {
  RadioPlan plan;
  plan.update({true, true}, Transport::Serial, 0);
  Radios on = plan.update({true, true}, std::nullopt, 10 * kSecond);
  CHECK(!on.wifi && !on.ble);
  on = plan.update({true, true}, std::nullopt, 40 * kSecond - 1);
  CHECK(!on.wifi && !on.ble);
  on = plan.update({true, true}, std::nullopt, 40 * kSecond);
  CHECK(on.wifi && on.ble);
  // A new session before then starts afresh.
  plan.update({true, true}, Transport::Tcp, 50 * kSecond);
  plan.update({true, true}, std::nullopt, 60 * kSecond);
  on = plan.update({true, true}, Transport::Tcp, 70 * kSecond);
  CHECK(on.wifi && !on.ble);
  on = plan.update({true, true}, std::nullopt, 75 * kSecond);
  CHECK(on.wifi && !on.ble);
  on = plan.update({true, true}, std::nullopt, 105 * kSecond);
  CHECK(on.wifi && on.ble);
}
