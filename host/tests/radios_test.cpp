// SPDX-License-Identifier: GPL-3.0-or-later
//
// Which radios a port keeps on: those the setting `radios` allows, less
// those a session on another transport switches off until 30 s after it
// ends.

#include "check.hpp"
#include "osc/fakes.hpp"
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

TEST(radios_stay_off_while_a_broken_session_may_be_resumed_back_30_s_after_expiry) {
  // With the device's holder: a session outlives its connection until it
  // expires (section 4.1), so its host can resume it over the same radio.
  osc::fakes::FakeHardware hardware;
  osc::fakes::MemoryStorage storage;
  osc::Device device({"0.1.0", "test", "7C1F0A93D2E4", 1}, {}, hardware, storage);
  RadioPlan plan;
  device.begin(0);
  device.opened(1, Transport::Tcp, 0);
  device.receive(1, "C1 HELLO 1", 0);
  device.closed(1, kSecond);
  Radios on = plan.update({true, true}, device.holder(), kSecond);
  CHECK(on.wifi && !on.ble);
  device.poll(60 * kSecond - 1);
  on = plan.update({true, true}, device.holder(), 60 * kSecond - 1);
  CHECK(on.wifi && !on.ble);
  device.poll(60 * kSecond);  // Expired.
  on = plan.update({true, true}, device.holder(), 60 * kSecond);
  CHECK(on.wifi && !on.ble);
  on = plan.update({true, true}, device.holder(), 90 * kSecond - 1);
  CHECK(on.wifi && !on.ble);
  on = plan.update({true, true}, device.holder(), 90 * kSecond);
  CHECK(on.wifi && on.ble);
}
