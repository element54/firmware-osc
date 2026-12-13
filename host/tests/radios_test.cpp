// SPDX-License-Identifier: GPL-3.0-or-later
//
// Which radios a port keeps on: those the setting `radios` allows, less
// those a session on another transport switches off until 30 s after it
// ends, and Wi-Fi beside an Ethernet cable.

#include "check.hpp"
#include "osc/ethernet.hpp"
#include "osc/fakes.hpp"
#include "osc/radios.hpp"

using osc::Cable;
using osc::Medium;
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

// --- Ports with Ethernet ---------------------------------------------------

namespace {
constexpr Radios kBoth{true, true};
constexpr Cable kNoChip{false, false, false};
constexpr Cable kUnplugged{true, false, false};
constexpr Cable kPlugged{true, true, false};
constexpr Cable kReady{true, true, true};
}  // namespace

TEST(without_an_ethernet_chip_wifi_does_not_wait_for_a_cable) {
  RadioPlan plan;
  const Radios on = plan.update(kBoth, std::optional<Medium>(), 0, kNoChip);
  CHECK(on.wifi && on.ble);
}

TEST(ethernet_and_wifi_sessions_are_told_apart) {
  RadioPlan plan;
  // Both are TCP for the device.
  Radios on = plan.update(kBoth, Medium::Ethernet, 0, kNoChip);
  CHECK(!on.wifi && !on.ble);
  on = plan.update(kBoth, Medium::Wifi, kSecond, kNoChip);
  CHECK(on.wifi && !on.ble);
  on = plan.update(kBoth, Medium::Usb, 2 * kSecond, kNoChip);
  CHECK(!on.wifi && !on.ble);
  on = plan.update(kBoth, Medium::Ble, 3 * kSecond, kNoChip);
  CHECK(!on.wifi && on.ble);
}

TEST(at_start_wifi_waits_for_a_cable) {
  RadioPlan plan;
  const osc::Micros start = kSecond;
  Radios on = plan.update(kBoth, std::nullopt, start, kUnplugged);
  CHECK(!on.wifi && on.ble);  // Bluetooth LE does not wait.
  on = plan.update(kBoth, std::nullopt, start + RadioPlan::kCableWithin - 1, kUnplugged);
  CHECK(!on.wifi);
  on = plan.update(kBoth, std::nullopt, start + RadioPlan::kCableWithin, kUnplugged);
  CHECK(on.wifi);
}

TEST(a_cable_found_at_start_gets_time_for_an_address) {
  RadioPlan plan;
  plan.update(kBoth, std::nullopt, 0, kUnplugged);
  const osc::Micros up = 3 * kSecond;
  CHECK(!plan.update(kBoth, std::nullopt, up, kPlugged).wifi);
  CHECK(!plan.update(kBoth, std::nullopt, up + RadioPlan::kAddressWithin - 1, kPlugged).wifi);
  // None came: Wi-Fi after all, until one does.
  CHECK(plan.update(kBoth, std::nullopt, up + RadioPlan::kAddressWithin, kPlugged).wifi);
  CHECK(plan.update(kBoth, std::nullopt, up + 100 * kSecond, kPlugged).wifi);
  CHECK(!plan.update(kBoth, std::nullopt, up + 101 * kSecond, kReady).wifi);
}

TEST(the_address_comes_within_the_time_wifi_waits_for_it) {
  // The link-local one, if nobody has it already, with a second to spare.
  using osc::LinkLocalFallback;
  CHECK(LinkLocalFallback::kAfter + LinkLocalFallback::kProbes * LinkLocalFallback::kProbeEvery +
            kSecond < RadioPlan::kAddressWithin);
}

TEST(wifi_is_off_while_the_cable_has_an_address_and_back_soon_after) {
  RadioPlan plan;
  plan.update(kBoth, std::nullopt, 0, kUnplugged);
  Radios on = plan.update(kBoth, std::nullopt, 10 * kSecond, kUnplugged);
  CHECK(on.wifi);
  on = plan.update(kBoth, std::nullopt, 20 * kSecond, kPlugged);
  CHECK(on.wifi);  // Still needed: no address yet.
  on = plan.update(kBoth, std::nullopt, 22 * kSecond, kReady);
  CHECK(!on.wifi && on.ble);
  on = plan.update(kBoth, std::nullopt, 500 * kSecond, kReady);
  CHECK(!on.wifi);
  const osc::Micros pulled = 600 * kSecond;
  CHECK(!plan.update(kBoth, std::nullopt, pulled, kUnplugged).wifi);
  CHECK(!plan.update(kBoth, std::nullopt, pulled + RadioPlan::kCableWithin - 1, kUnplugged).wifi);
  CHECK(plan.update(kBoth, std::nullopt, pulled + RadioPlan::kCableWithin, kUnplugged).wifi);
}

TEST(a_cable_back_at_once_keeps_wifi_off) {
  RadioPlan plan;
  plan.update(kBoth, std::nullopt, 0, kReady);
  plan.update(kBoth, std::nullopt, 100 * kSecond, kUnplugged);
  plan.update(kBoth, std::nullopt, 103 * kSecond, kPlugged);
  CHECK(!plan.update(kBoth, std::nullopt, 110 * kSecond, kPlugged).wifi);
  CHECK(!plan.update(kBoth, std::nullopt, 112 * kSecond, kReady).wifi);
}

TEST(wifi_comes_back_when_the_address_is_lost_with_the_cable_in) {
  RadioPlan plan;
  plan.update(kBoth, std::nullopt, 0, kReady);
  const osc::Micros lost = 1000 * kSecond;
  CHECK(!plan.update(kBoth, std::nullopt, lost, kPlugged).wifi);
  CHECK(!plan.update(kBoth, std::nullopt, lost + RadioPlan::kCableWithin - 1, kPlugged).wifi);
  CHECK(plan.update(kBoth, std::nullopt, lost + RadioPlan::kCableWithin, kPlugged).wifi);
}

TEST(a_session_over_wifi_keeps_it_on_beside_the_cable_until_it_ends) {
  RadioPlan plan;
  plan.update(kBoth, std::nullopt, 0, kUnplugged);
  CHECK(plan.update(kBoth, std::nullopt, 10 * kSecond, kUnplugged).wifi);
  CHECK(plan.update(kBoth, Medium::Wifi, 20 * kSecond, kUnplugged).wifi);
  CHECK(plan.update(kBoth, Medium::Wifi, 30 * kSecond, kReady).wifi);
  CHECK(plan.update(kBoth, Medium::Wifi, 3000 * kSecond, kReady).wifi);
  // The answer to BYE goes out first; then off, with no 30 s of waiting.
  const osc::Micros ended = 3000 * kSecond;
  CHECK(plan.update(kBoth, std::nullopt, ended + 1, kReady).wifi);
  CHECK(plan.update(kBoth, std::nullopt, ended + RadioPlan::kWifiLinger - 1, kReady).wifi);
  CHECK(!plan.update(kBoth, std::nullopt, ended + RadioPlan::kWifiLinger, kReady).wifi);
}

TEST(a_wifi_session_resumed_over_the_cable_switches_wifi_off) {
  RadioPlan plan;
  plan.update(kBoth, std::nullopt, 0, kUnplugged);
  plan.update(kBoth, std::nullopt, 10 * kSecond, kUnplugged);
  CHECK(plan.update(kBoth, Medium::Wifi, 20 * kSecond, kReady).wifi);
  const Radios on = plan.update(kBoth, Medium::Ethernet, 21 * kSecond, kReady);
  CHECK(!on.wifi && !on.ble);
}

TEST(an_ethernet_session_keeps_the_radios_off_after_the_cable_is_pulled) {
  // As over USB: its host may resume it until it expires; 30 s later they
  // are back.
  RadioPlan plan;
  plan.update(kBoth, Medium::Ethernet, 0, kReady);
  Radios on = plan.update(kBoth, Medium::Ethernet, 50 * kSecond, kUnplugged);
  CHECK(!on.wifi && !on.ble);
  on = plan.update(kBoth, std::nullopt, 60 * kSecond, kUnplugged);
  CHECK(!on.wifi && !on.ble);
  on = plan.update(kBoth, std::nullopt, 90 * kSecond, kUnplugged);
  CHECK(on.wifi && on.ble);
}

TEST(the_cable_never_switches_on_a_radio_not_allowed) {
  RadioPlan plan;
  plan.update({false, false}, std::nullopt, 0, kUnplugged);
  const Radios on = plan.update({false, false}, std::nullopt, 100 * kSecond, kUnplugged);
  CHECK(!on.wifi && !on.ble);
}
