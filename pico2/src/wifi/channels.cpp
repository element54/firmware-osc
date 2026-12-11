// SPDX-License-Identifier: GPL-3.0-or-later

#include "channels.hpp"

#include <algorithm>
#include <cstring>

#include "osrp/ring.hpp"

namespace osc {

namespace {

struct Chunk {
  uint16_t length;
  char data[256];
};

struct Name {
  uint8_t length;
  char text[osrp::Device::kMaxName];
};

osrp::Ring<HostMessage, 16> to_device;
/// 8 KB, as much as the ESP32 port keeps for a TCP host.
osrp::Ring<Chunk, 32> to_tcp;
osrp::Ring<Name, 4> names;

}  // namespace

void post(HostMessage::Kind kind, std::string_view text, const char* level) {
  HostMessage message;
  message.kind = kind;
  message.level = level;
  message.length = static_cast<uint16_t>(std::min(text.size(), osrp::kMaxLine));
  std::memcpy(message.text, text.data(), message.length);
  to_device.push(message);
}

bool take_tcp_output(std::string& text) {
  Chunk chunk;
  if (!to_tcp.pop(chunk)) return false;
  text.assign(chunk.data, chunk.length);
  return true;
}

bool take_name(std::string& name) {
  Name latest;
  bool changed = false;
  while (names.pop(latest)) changed = true;
  if (changed) name.assign(latest.text, latest.length);
  return changed;
}

bool take_host_message(HostMessage& message) {
  return to_device.pop(message);
}

void tcp_send(std::string_view text) {
  while (!text.empty()) {
    Chunk chunk;
    chunk.length = static_cast<uint16_t>(std::min(text.size(), sizeof chunk.data));
    std::memcpy(chunk.data, text.data(), chunk.length);
    if (!to_tcp.push(chunk)) return;
    text.remove_prefix(chunk.length);
  }
}

bool post_name(const std::string& name) {
  Name message;
  message.length = static_cast<uint8_t>(std::min(name.size(), sizeof message.text));
  std::memcpy(message.text, name.data(), message.length);
  return names.push(message);
}

}  // namespace osc
