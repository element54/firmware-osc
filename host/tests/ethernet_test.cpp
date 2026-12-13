// SPDX-License-Identifier: GPL-3.0-or-later
//
// Ethernet without the hardware: its settings, the fixed address they give
// and the link-local address used when no DHCP server answers.

#include <set>

#include "check.hpp"
#include "osc/ethernet.hpp"
#include "osc/fakes.hpp"

namespace {

constexpr osc::Micros kSecond = 1'000'000;

constexpr uint32_t ip(uint32_t a, uint32_t b, uint32_t c, uint32_t d) {
  return a << 24 | b << 16 | c << 8 | d;
}

std::string refuse(const std::string& address, const std::string& netmask,
                   const std::string& gateway) {
  return osc::refuse_ethernet_settings(
      {{"eth_address", address}, {"eth_netmask", netmask}, {"eth_gateway", gateway}});
}

bool takes(const std::string& address, const std::string& netmask, const std::string& gateway) {
  return refuse(address, netmask, gateway).empty();
}

}  // namespace

TEST(ipv4_addresses_are_read_strictly) {
  CHECK(osc::parse_ipv4("192.168.1.50") == ip(192, 168, 1, 50));
  CHECK(osc::parse_ipv4("0.0.0.0") == uint32_t{0});
  CHECK(osc::parse_ipv4("255.255.255.255") == 0xFFFFFFFFu);
  for (const char* bad : {"", "1.2.3", "1.2.3.4.5", "1.2.3.", ".1.2.3", "1..2.3", "256.1.1.1",
                          "01.2.3.4", "1.2.3.4 ", " 1.2.3.4", "1.2.3.x", "-1.2.3.4", "0x1.2.3.4"}) {
    CHECK(!osc::parse_ipv4(bad).has_value());
  }
}

TEST(ethernet_settings_are_protected_and_wait_for_a_restart) {
  const auto settings = osc::ethernet_settings();
  CHECK_EQ(settings.size(), std::size_t(3));
  CHECK_EQ(settings[0].key, std::string("eth_address"));
  CHECK_EQ(settings[1].key, std::string("eth_netmask"));
  CHECK_EQ(settings[2].key, std::string("eth_gateway"));
  std::map<std::string, std::string> defaults;
  for (const osc::Setting& s : settings) {
    CHECK(s.auth);
    CHECK(s.restart);
    CHECK(s.type == osc::Setting::Type::Text);
    CHECK(osc::setting_valid(s));
    CHECK(osc::setting_fits(s));
    defaults[s.key] = s.initial;
  }
  // By DHCP at first, and the defaults are taken (BOOT held 5 s).
  CHECK_EQ(defaults["eth_address"], std::string(""));
  CHECK(osc::refuse_ethernet_settings(defaults).empty());
}

TEST(a_fixed_address_needs_a_netmask_that_fits) {
  CHECK(takes("192.168.1.50", "255.255.255.0", "192.168.1.1"));
  CHECK(takes("192.168.1.50", "255.255.255.0", ""));  // Without a router.
  CHECK(takes("10.1.2.3", "255.0.0.0", "10.200.0.1"));
  CHECK(takes("192.168.1.1", "255.255.255.252", "192.168.1.2"));
  CHECK(takes("169.254.10.20", "255.255.0.0", ""));
  // Netmasks.
  CHECK(!takes("192.168.1.50", "", ""));
  CHECK(!takes("192.168.1.50", "255.0.255.0", ""));
  CHECK(!takes("192.168.1.50", "255.255.255.1", ""));
  CHECK(!takes("192.168.1.50", "0.0.0.0", ""));
  CHECK(!takes("192.168.1.50", "254.0.0.0", ""));
  CHECK(!takes("192.168.1.50", "255.255.255.254", ""));
  CHECK(!takes("192.168.1.50", "255.255.255.255", ""));
  CHECK(!takes("192.168.1.50", "24", ""));
  // Addresses no host can have.
  CHECK(!takes("0.0.0.0", "255.255.255.0", ""));
  CHECK(!takes("0.1.2.3", "255.255.255.0", ""));
  CHECK(!takes("127.0.0.1", "255.0.0.0", ""));
  CHECK(!takes("224.0.0.1", "255.255.255.0", ""));
  CHECK(!takes("255.255.255.255", "255.255.255.0", ""));
  CHECK(!takes("192.168.1.0", "255.255.255.0", ""));
  CHECK(!takes("192.168.1.255", "255.255.255.0", ""));
  CHECK(!takes("track", "255.255.255.0", ""));
  // The setup access point's own.
  CHECK(!takes("192.168.4.1", "255.255.255.0", ""));
  CHECK(takes("192.168.4.2", "255.255.255.0", ""));
}

TEST(the_gateway_is_another_host_in_the_network) {
  CHECK(!takes("192.168.1.50", "255.255.255.0", "192.168.2.1"));
  CHECK(!takes("192.168.1.50", "255.255.255.0", "192.168.1.50"));
  CHECK(!takes("192.168.1.50", "255.255.255.0", "192.168.1.0"));
  CHECK(!takes("192.168.1.50", "255.255.255.0", "192.168.1.255"));
  CHECK(!takes("192.168.1.50", "255.255.255.0", "0.0.0.0"));
  CHECK(!takes("192.168.1.50", "255.255.255.0", "router"));
}

TEST(without_a_fixed_address_the_others_wait_but_must_be_addresses) {
  CHECK(takes("", "255.255.255.0", ""));
  CHECK(takes("", "", ""));
  CHECK(takes("", "255.255.255.0", "192.168.1.1"));
  CHECK(!takes("", "255.0.255.0", ""));
  CHECK(!takes("", "mask", ""));
  CHECK(!takes("", "", "router"));
  // Settings of a port without Ethernet.
  CHECK(osc::refuse_ethernet_settings({{"wifi_ssid", "Track"}}).empty());
}

TEST(the_fixed_address_comes_from_the_settings) {
  const auto fixed = osc::fixed_address("192.168.1.50", "255.255.255.0", "192.168.1.1");
  CHECK(fixed.has_value());
  if (fixed) {
    CHECK_EQ(fixed->address, ip(192, 168, 1, 50));
    CHECK_EQ(fixed->netmask, ip(255, 255, 255, 0));
    CHECK_EQ(fixed->gateway, ip(192, 168, 1, 1));
  }
  const auto alone = osc::fixed_address("192.168.1.50", "255.255.255.0", "");
  CHECK(alone.has_value() && alone->gateway == 0);
  // DHCP: no address, or (never stored) one that does not fit.
  CHECK(!osc::fixed_address("", "255.255.255.0", "192.168.1.1").has_value());
  CHECK(!osc::fixed_address("192.168.1.50", "", "").has_value());
}

TEST(a_port_with_ethernet_refuses_for_radio_and_ethernet) {
  osc::NetworkSettingsPort port;
  osc::Features features;
  features.settings = osc::radio_settings(true, true);
  for (const osc::Setting& s : osc::ethernet_settings()) features.settings.push_back(s);
  features.settings_port = &port;
  osc::fakes::FakeHardware hardware;
  osc::fakes::MemoryStorage storage;
  osc::Device device({"0.1.0", "test", "7C1F0A93D2E4", 1}, {}, hardware, storage, features);
  device.begin(0);
  std::string why;
  CHECK(!device.change({{"eth_address", "192.168.1.50"}, {"eth_gateway", "10.0.0.1"}}, 0, &why));
  CHECK(!why.empty());
  why.clear();
  CHECK(!device.change({{"wifi_password", "short"}}, 0, &why));
  CHECK(!why.empty());
  CHECK(device.change({{"eth_address", "192.168.1.50"}}, 0));
  // In force after a restart only; BOOT held 5 s takes it back.
  CHECK_EQ(*device.setting("eth_address"), std::string(""));
  osc::Device again({"0.1.0", "test", "7C1F0A93D2E4", 2}, {}, hardware, storage, features);
  again.begin(0);
  CHECK_EQ(*again.setting("eth_address"), std::string("192.168.1.50"));
  CHECK(again.reset_settings(0));
  osc::Device reset({"0.1.0", "test", "7C1F0A93D2E4", 3}, {}, hardware, storage, features);
  reset.begin(0);
  CHECK_EQ(*reset.setting("eth_address"), std::string(""));
  CHECK_EQ(*reset.setting("eth_netmask"), std::string("255.255.255.0"));
}

TEST(link_local_addresses_lie_in_the_range_hosts_may_choose) {
  const uint8_t mac[6] = {0x7C, 0x1F, 0x0A, 0x93, 0xD2, 0xE4};
  const uint8_t other[6] = {0x7C, 0x1F, 0x0A, 0x93, 0xD2, 0xE5};
  std::set<uint32_t> seen;
  for (uint32_t attempt = 0; attempt < 5000; ++attempt) {
    const uint32_t address = osc::link_local_address(mac, attempt);
    // RFC 3927: 169.254.1.0 to 169.254.254.255.
    CHECK(address >= ip(169, 254, 1, 0) && address <= ip(169, 254, 254, 255));
    if (attempt < 10) seen.insert(address);
  }
  // Another one after a conflict, the same one after a restart.
  CHECK_EQ(seen.size(), std::size_t(10));
  CHECK_EQ(osc::link_local_address(mac, 0), osc::link_local_address(mac, 0));
  CHECK(osc::link_local_address(mac, 0) != osc::link_local_address(other, 0));
}

TEST(a_link_local_address_is_tried_once_dhcp_gave_none) {
  osc::LinkLocalFallback fallback;
  const osc::Micros after = osc::LinkLocalFallback::kAfter;
  CHECK(!fallback.update(false, 0, 0));
  CHECK(!fallback.update(false, 0, 100 * kSecond));  // No cable.
  const osc::Micros up = 200 * kSecond;
  CHECK(!fallback.update(true, 0, up));
  CHECK(!fallback.update(true, 0, up + after - 1));
  CHECK(fallback.update(true, 0, up + after));
  CHECK(!fallback.update(true, 0, up + after + 1));  // Once.
  CHECK(!fallback.update(true, ip(169, 254, 7, 7), up + after + 8 * kSecond));
  // A DHCP server appeared, and its lease ran out later: tried again.
  const osc::Micros lost = up + 1000 * kSecond;
  CHECK(!fallback.update(true, ip(192, 168, 1, 50), lost - 1));
  CHECK(!fallback.update(true, 0, lost));
  CHECK(fallback.update(true, 0, lost + after));
}

TEST(the_wait_for_dhcp_begins_anew_with_the_cable) {
  osc::LinkLocalFallback fallback;
  const osc::Micros after = osc::LinkLocalFallback::kAfter;
  fallback.update(true, 0, 0);
  CHECK(!fallback.update(false, 0, after - 2));
  CHECK(!fallback.update(true, 0, after - 1));
  CHECK(!fallback.update(true, 0, after));
  CHECK(fallback.update(true, 0, 2 * after - 1));
}
