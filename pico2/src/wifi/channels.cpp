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
/// 4 KB, as much as core 0 keeps for a Bluetooth LE host besides.
osrp::Ring<Chunk, 16> to_ble;
osrp::Ring<Name, 4> names;

}  // namespace

void post(HostMessage::Kind kind, Source source, std::string_view text, const char* level) {
  HostMessage message;
  message.kind = kind;
  message.source = source;
  message.level = level;
  message.length = static_cast<uint16_t>(std::min(text.size(), osrp::kMaxLine));
  std::memcpy(message.text, text.data(), message.length);
  to_device.push(message);
}

namespace {

template <uint32_t N>
bool take_from(osrp::Ring<Chunk, N>& ring, std::string& text) {
  Chunk chunk;
  if (!ring.pop(chunk)) return false;
  text.assign(chunk.data, chunk.length);
  return true;
}

template <uint32_t N>
void send_to(osrp::Ring<Chunk, N>& ring, std::string_view text) {
  while (!text.empty()) {
    Chunk chunk;
    chunk.length = static_cast<uint16_t>(std::min(text.size(), sizeof chunk.data));
    std::memcpy(chunk.data, text.data(), chunk.length);
    if (!ring.push(chunk)) return;
    text.remove_prefix(chunk.length);
  }
}

}  // namespace

bool take_tcp_output(std::string& text) {
  return take_from(to_tcp, text);
}

bool take_ble_output(std::string& text) {
  return take_from(to_ble, text);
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
  send_to(to_tcp, text);
}

void ble_send(std::string_view text) {
  send_to(to_ble, text);
}

bool post_name(const std::string& name) {
  Name message;
  message.length = static_cast<uint8_t>(std::min(name.size(), sizeof message.text));
  std::memcpy(message.text, name.data(), message.length);
  return names.push(message);
}

}  // namespace osc
