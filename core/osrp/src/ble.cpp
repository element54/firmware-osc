// SPDX-License-Identifier: GPL-3.0-or-later

#include "osrp/ble.hpp"

namespace osrp {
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

std::string device_name(const std::string& uid, const std::string& name) {
  return "OSRP " + (name.empty() ? uid : name);
}

std::string_view cut(std::string_view text, std::size_t max) {
  if (text.size() <= max) return text;
  std::size_t end = max;
  // Back to the first byte of the character the cut falls into.
  while (end > 0 && (static_cast<unsigned char>(text[end]) & 0xC0) == 0x80) --end;
  return text.substr(0, end);
}

}  // namespace ble
}  // namespace osrp
