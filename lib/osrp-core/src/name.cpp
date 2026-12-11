// SPDX-License-Identifier: GPL-3.0-or-later

#include "osrp/name.hpp"

namespace osrp {

std::string advertised_name(const std::string& uid, const std::string& name) {
  return "OSRP " + (name.empty() ? uid : name);
}

std::string_view cut_utf8(std::string_view text, std::size_t max) {
  if (text.size() <= max) return text;
  std::size_t end = max;
  // Back to the first byte of the character the cut falls into.
  while (end > 0 && (static_cast<unsigned char>(text[end]) & 0xC0) == 0x80) --end;
  return text.substr(0, end);
}

std::string instance_name(const std::string& uid, const std::string& name) {
  return std::string(cut_utf8(advertised_name(uid, name), kMaxInstanceName));
}

}  // namespace osrp
