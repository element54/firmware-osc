// SPDX-License-Identifier: GPL-3.0-or-later
//
// The name a device advertises on every transport that has one (section 3
// of the OSRP specification): in its Bluetooth LE advertisement and as its
// mDNS instance name.

#include <string>

#include "check.hpp"
#include "osc/name.hpp"

TEST(advertised_name_starts_with_osrp) {
  // The name people gave it, else the uid.
  CHECK_EQ(osc::advertised_name("7C1F0A93D2E4", ""), std::string("OSRP 7C1F0A93D2E4"));
  CHECK_EQ(osc::advertised_name("7C1F0A93D2E4", "Basement"), std::string("OSRP Basement"));
}

TEST(name_is_cut_to_fit_without_tearing_a_character) {
  CHECK_EQ(std::string(osc::cut_utf8("OSRP Basement", 29)), std::string("OSRP Basement"));
  CHECK_EQ(std::string(osc::cut_utf8("OSRP Basement", 8)), std::string("OSRP Bas"));
  // "Bühne": the ü is two bytes, and half of it is no character.
  CHECK_EQ(std::string(osc::cut_utf8("OSRP B\xc3\xbchne", 7)), std::string("OSRP B"));
  CHECK_EQ(std::string(osc::cut_utf8("OSRP B\xc3\xbchne", 8)), std::string("OSRP B\xc3\xbc"));
  // A three-byte character (the euro sign) cut after one or two bytes.
  CHECK_EQ(std::string(osc::cut_utf8("OSRP \xe2\x82\xac", 6)), std::string("OSRP "));
  CHECK_EQ(std::string(osc::cut_utf8("OSRP \xe2\x82\xac", 7)), std::string("OSRP "));
  CHECK_EQ(std::string(osc::cut_utf8("OSRP \xe2\x82\xac", 8)), std::string("OSRP \xe2\x82\xac"));
}

TEST(mdns_instance_name_is_the_advertised_name_cut_to_63_bytes) {
  CHECK_EQ(osc::instance_name("7C1F0A93D2E4", ""), std::string("OSRP 7C1F0A93D2E4"));
  CHECK_EQ(osc::instance_name("7C1F0A93D2E4", "Basement"), std::string("OSRP Basement"));
  // 5 bytes of "OSRP " and 58 of the name fit; the 59th does not.
  const std::string fits(58, 'x');
  CHECK_EQ(osc::instance_name("7C1F0A93D2E4", fits), "OSRP " + fits);
  CHECK_EQ(osc::instance_name("7C1F0A93D2E4", fits + "y"), "OSRP " + fits);
  // Not inside a character: an ü over the 63rd byte goes whole.
  CHECK_EQ(osc::instance_name("7C1F0A93D2E4", std::string(57, 'x') + "\xc3\xbc"),
           "OSRP " + std::string(57, 'x'));
}

TEST(host_and_access_point_names_come_from_the_uid) {
  // The mDNS and DHCP host name: the uid in lower case.
  CHECK_EQ(osc::host_name("7C1F0A93D2E4"), std::string("osrp-7c1f0a93d2e4"));
  // The setup access point: the uid's last four digits.
  CHECK_EQ(osc::access_point_name("7C1F0A93D2E4"), std::string("OSC-D2E4"));
  CHECK_EQ(osc::access_point_name("A1"), std::string("OSC-A1"));
}
