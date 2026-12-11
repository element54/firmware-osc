// SPDX-License-Identifier: GPL-3.0-or-later

#include "osc/ble.hpp"

#include "osc/name.hpp"

namespace osc {
namespace ble {

namespace {

int hex_digit(char c) {
  if (c >= '0' && c <= '9') return c - '0';
  if (c >= 'a' && c <= 'f') return c - 'a' + 10;
  if (c >= 'A' && c <= 'F') return c - 'A' + 10;
  return -1;
}

}  // namespace

bool parse_uuid(std::string_view text, Uuid& out) {
  if (text.size() != 36) return false;
  std::size_t byte = 0;
  for (std::size_t i = 0; i < text.size();) {
    if (i == 8 || i == 13 || i == 18 || i == 23) {
      if (text[i] != '-') return false;
      ++i;
      continue;
    }
    const int high = hex_digit(text[i]);
    const int low = i + 1 < text.size() ? hex_digit(text[i + 1]) : -1;
    if (high < 0 || low < 0 || byte >= out.size()) return false;
    out[byte++] = static_cast<uint8_t>(high * 16 + low);
    i += 2;
  }
  return byte == out.size();
}

std::vector<uint8_t> scan_response(std::string_view uid, std::string_view name) {
  constexpr std::size_t kMax = 31;
  std::vector<uint8_t> bytes;
  std::vector<uint8_t> id;
  for (std::size_t i = 0; i + 1 < uid.size(); i += 2) {
    id.push_back(static_cast<uint8_t>(hex_digit(uid[i]) * 16 + hex_digit(uid[i + 1])));
  }
  Uuid service{};
  parse_uuid(kService, service);
  bytes.push_back(static_cast<uint8_t>(1 + service.size() + 1 + id.size()));
  bytes.push_back(0x21);
  for (auto it = service.rbegin(); it != service.rend(); ++it) bytes.push_back(*it);
  bytes.push_back(0x01);
  bytes.insert(bytes.end(), id.begin(), id.end());
  if (bytes.size() + 3 > kMax) return bytes;
  const std::string_view shown = cut_utf8(name, kMax - bytes.size() - 2);
  if (shown.empty()) return bytes;
  bytes.push_back(static_cast<uint8_t>(shown.size() + 1));
  bytes.push_back(shown.size() == name.size() ? 0x09 : 0x08);
  bytes.insert(bytes.end(), shown.begin(), shown.end());
  return bytes;
}

}  // namespace ble
}  // namespace osc
