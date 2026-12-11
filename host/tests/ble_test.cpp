// SPDX-License-Identifier: GPL-3.0-or-later
//
// What every port's Bluetooth LE link shares: the service as section 3 of
// the OSRP specification gives it, the size of a piece and when it
// lets a host pair (the name it advertises is in name_test.cpp).

#include <cstdint>
#include <string>
#include <vector>

#include "check.hpp"
#include "osc/ble.hpp"

namespace {

std::string hex(const osc::ble::Uuid& uuid) {
  static const char* digits = "0123456789abcdef";
  std::string text;
  for (uint8_t byte : uuid) {
    text += digits[byte >> 4];
    text += digits[byte & 15];
  }
  return text;
}

constexpr osc::Micros kSecond = 1'000'000;

}  // namespace

TEST(ble_uuids_are_those_of_the_specification) {
  CHECK_EQ(std::string(osc::ble::kService), std::string("e851b854-500b-458e-b8c2-f2f49bc8574d"));
  CHECK_EQ(std::string(osc::ble::kToDevice),
           std::string("9c590e76-ae06-46bb-93cc-816239508219"));
  CHECK_EQ(std::string(osc::ble::kFromDevice),
           std::string("c8fb700f-9b9b-4979-a065-a26059653a9d"));
}

TEST(ble_uuid_is_read_in_the_order_written) {
  osc::ble::Uuid uuid{};
  CHECK(osc::ble::parse_uuid(osc::ble::kService, uuid));
  CHECK_EQ(hex(uuid), std::string("e851b854500b458eb8c2f2f49bc8574d"));
  CHECK_EQ(uuid[0], 0xe8);
  CHECK_EQ(uuid[15], 0x4d);
  CHECK(osc::ble::parse_uuid("C8FB700F-9B9B-4979-A065-A26059653A9D", uuid));
  CHECK_EQ(hex(uuid), std::string("c8fb700f9b9b4979a065a26059653a9d"));
}

TEST(ble_uuid_refuses_what_is_not_one) {
  osc::ble::Uuid uuid{};
  CHECK(!osc::ble::parse_uuid("", uuid));
  CHECK(!osc::ble::parse_uuid("e851b854500b458eb8c2f2f49bc8574d", uuid));
  CHECK(!osc::ble::parse_uuid("e851b854-500b-458e-b8c2-f2f49bc8574", uuid));
  CHECK(!osc::ble::parse_uuid("e851b854-500b-458e-b8c2-f2f49bc8574d0", uuid));
  CHECK(!osc::ble::parse_uuid("e851b854-500b-458e-b8c2-f2f49bc8574g", uuid));
  CHECK(!osc::ble::parse_uuid("e851b854-500b-458e-b8c2f-2f49bc8574d", uuid));
}

TEST(ble_piece_is_the_mtu_without_the_att_header) {
  CHECK_EQ(osc::ble::piece_size(23), 20u);
  CHECK_EQ(osc::ble::piece_size(247), 244u);
  CHECK_EQ(osc::ble::piece_size(517), 514u);
  // An MTU below the least Bluetooth allows counts as that least.
  CHECK_EQ(osc::ble::piece_size(0), 20u);
  CHECK_EQ(osc::ble::piece_size(5), 20u);
}

TEST(ble_pairing_is_open_while_no_host_is_bonded) {
  osc::ble::Pairing pairing;
  CHECK(pairing.allowed(0, 0));
  CHECK(pairing.allowed(3600 * kSecond, 0));
  CHECK(!pairing.allowed(0, 1));
  CHECK(!pairing.allowed(3600 * kSecond, 2));
}

TEST(ble_pairing_opens_for_two_minutes_when_asked) {
  osc::ble::Pairing pairing;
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
  osc::ble::Pairing pairing;
  pairing.open(0);
  pairing.close();
  CHECK(!pairing.allowed(kSecond, 1));
  CHECK(pairing.allowed(kSecond, 0));
}

TEST(ble_a_link_has_5_s_to_subscribe_30_s_in_the_pairing_window) {
  osc::ble::Pairing pairing;
  CHECK_EQ(pairing.subscribe_within(0), 5 * kSecond);
  pairing.open(10 * kSecond);
  CHECK_EQ(pairing.subscribe_within(10 * kSecond), 30 * kSecond);
  CHECK_EQ(pairing.subscribe_within(130 * kSecond), 5 * kSecond);
}

TEST(ble_scan_response_begins_with_the_service_data_of_the_specification) {
  // Section 3.2: for 7C1F0A93D2E4 the AD bytes 18 21, the UUID in
  // little-endian order, 01 7C 1F 0A 93 D2 E4; then the name as fits.
  const auto bytes = osc::ble::scan_response("7C1F0A93D2E4", "OSRP Basement");
  const std::vector<uint8_t> head = {0x18, 0x21, 0x4d, 0x57, 0xc8, 0x9b, 0xf4, 0xf2, 0xc2, 0xb8,
                                     0x8e, 0x45, 0x0b, 0x50, 0x54, 0xb8, 0x51, 0xe8,
                                     0x01, 0x7C, 0x1F, 0x0A, 0x93, 0xD2, 0xE4};
  CHECK(bytes.size() == 31);
  CHECK(std::vector<uint8_t>(bytes.begin(), bytes.begin() + 25) == head);
  // Shortened Local Name: four bytes fit.
  CHECK(bytes[25] == 5);
  CHECK(bytes[26] == 0x08);
  CHECK(std::string(bytes.begin() + 27, bytes.end()) == "OSRP");
  // A name that fits whole is the Complete Local Name.
  const auto short_name = osc::ble::scan_response("7C1F0A93D2E4", "OSRP");
  CHECK(short_name[26] == 0x09);
  // A uid of 16 digits leaves room for two bytes of the name, cut at a
  // character: "é" takes two.
  const auto long_uid = osc::ble::scan_response("0123456789ABCDEF", "Oé");
  CHECK(long_uid.size() == 30);
  CHECK(long_uid[0] == 26);
  CHECK(long_uid[28] == 0x08);
  CHECK(long_uid[29] == 'O');
}
