// SPDX-License-Identifier: GPL-3.0-or-later
//
// What every port's Bluetooth LE link shares: the service as section 3 of
// the OSRP specification gives it, the size of a piece, the name it
// advertises and when it lets a host pair.

#include <cstdint>
#include <string>

#include "check.hpp"
#include "osrp/ble.hpp"

namespace {

std::string hex(const osrp::ble::Uuid& uuid) {
  static const char* digits = "0123456789abcdef";
  std::string text;
  for (uint8_t byte : uuid) {
    text += digits[byte >> 4];
    text += digits[byte & 15];
  }
  return text;
}

constexpr osrp::Micros kSecond = 1'000'000;

}  // namespace

TEST(ble_uuids_are_those_of_the_specification) {
  CHECK_EQ(std::string(osrp::ble::kService), std::string("e851b854-500b-458e-b8c2-f2f49bc8574d"));
  CHECK_EQ(std::string(osrp::ble::kToDevice),
           std::string("9c590e76-ae06-46bb-93cc-816239508219"));
  CHECK_EQ(std::string(osrp::ble::kFromDevice),
           std::string("c8fb700f-9b9b-4979-a065-a26059653a9d"));
}

TEST(ble_uuid_is_read_in_the_order_written) {
  osrp::ble::Uuid uuid{};
  CHECK(osrp::ble::parse_uuid(osrp::ble::kService, uuid));
  CHECK_EQ(hex(uuid), std::string("e851b854500b458eb8c2f2f49bc8574d"));
  CHECK_EQ(uuid[0], 0xe8);
  CHECK_EQ(uuid[15], 0x4d);
  CHECK(osrp::ble::parse_uuid("C8FB700F-9B9B-4979-A065-A26059653A9D", uuid));
  CHECK_EQ(hex(uuid), std::string("c8fb700f9b9b4979a065a26059653a9d"));
}

TEST(ble_uuid_refuses_what_is_not_one) {
  osrp::ble::Uuid uuid{};
  CHECK(!osrp::ble::parse_uuid("", uuid));
  CHECK(!osrp::ble::parse_uuid("e851b854500b458eb8c2f2f49bc8574d", uuid));
  CHECK(!osrp::ble::parse_uuid("e851b854-500b-458e-b8c2-f2f49bc8574", uuid));
  CHECK(!osrp::ble::parse_uuid("e851b854-500b-458e-b8c2-f2f49bc8574d0", uuid));
  CHECK(!osrp::ble::parse_uuid("e851b854-500b-458e-b8c2-f2f49bc8574g", uuid));
  CHECK(!osrp::ble::parse_uuid("e851b854-500b-458e-b8c2f-2f49bc8574d", uuid));
}

TEST(ble_piece_is_the_mtu_without_the_att_header) {
  CHECK_EQ(osrp::ble::piece_size(23), 20u);
  CHECK_EQ(osrp::ble::piece_size(247), 244u);
  CHECK_EQ(osrp::ble::piece_size(517), 514u);
  // An MTU below the least Bluetooth allows counts as that least.
  CHECK_EQ(osrp::ble::piece_size(0), 20u);
  CHECK_EQ(osrp::ble::piece_size(5), 20u);
}

TEST(ble_name_starts_with_osrp) {
  // As the mDNS instance name: the name people gave it, else the uid.
  CHECK_EQ(osrp::ble::device_name("7C1F0A93D2E4", ""), std::string("OSRP 7C1F0A93D2E4"));
  CHECK_EQ(osrp::ble::device_name("7C1F0A93D2E4", "Basement"), std::string("OSRP Basement"));
}

TEST(ble_name_is_cut_to_fit_without_tearing_a_character) {
  CHECK_EQ(std::string(osrp::ble::cut("OSRP Basement", 29)), std::string("OSRP Basement"));
  CHECK_EQ(std::string(osrp::ble::cut("OSRP Basement", 8)), std::string("OSRP Bas"));
  // "Bühne": the ü is two bytes, and half of it is no character.
  CHECK_EQ(std::string(osrp::ble::cut("OSRP B\xc3\xbchne", 7)), std::string("OSRP B"));
  CHECK_EQ(std::string(osrp::ble::cut("OSRP B\xc3\xbchne", 8)), std::string("OSRP B\xc3\xbc"));
  // A three-byte character (the euro sign) cut after one or two bytes.
  CHECK_EQ(std::string(osrp::ble::cut("OSRP \xe2\x82\xac", 6)), std::string("OSRP "));
  CHECK_EQ(std::string(osrp::ble::cut("OSRP \xe2\x82\xac", 7)), std::string("OSRP "));
  CHECK_EQ(std::string(osrp::ble::cut("OSRP \xe2\x82\xac", 8)), std::string("OSRP \xe2\x82\xac"));
}

TEST(ble_pairing_is_open_while_no_host_is_bonded) {
  osrp::ble::Pairing pairing;
  CHECK(pairing.allowed(0, 0));
  CHECK(pairing.allowed(3600 * kSecond, 0));
  CHECK(!pairing.allowed(0, 1));
  CHECK(!pairing.allowed(3600 * kSecond, 2));
}

TEST(ble_pairing_opens_for_two_minutes_when_asked) {
  osrp::ble::Pairing pairing;
  pairing.open(10 * kSecond);
  CHECK(pairing.allowed(10 * kSecond, 1));
  CHECK(pairing.allowed(129 * kSecond, 1));
  CHECK(!pairing.allowed(130 * kSecond, 1));
  CHECK(!pairing.allowed(500 * kSecond, 1));
  // Opened again, it counts from then.
  pairing.open(600 * kSecond);
  CHECK(pairing.allowed(700 * kSecond, 1));
  CHECK(!pairing.allowed(720 * kSecond, 1));
}

TEST(ble_pairing_closes_when_asked) {
  osrp::ble::Pairing pairing;
  pairing.open(0);
  pairing.close();
  CHECK(!pairing.allowed(kSecond, 1));
  CHECK(pairing.allowed(kSecond, 0));
}
