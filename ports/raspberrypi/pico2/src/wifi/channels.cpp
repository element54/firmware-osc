// SPDX-License-Identifier: GPL-3.0-or-later

#include "channels.hpp"

#include <algorithm>
#include <atomic>
#include <cstring>

#include "osc/ring.hpp"

#include <Arduino.h>

namespace osc {

namespace {

struct Chunk {
  uint16_t length;
  char data[256];
};

struct Name {
  uint8_t length;
  char text[osc::Device::kMaxName];
};

osc::Ring<HostMessage, 16> to_device;
/// 8 KB, as much as the ESP32 port keeps for a TCP host.
osc::Ring<Chunk, 32> to_tcp;
/// 4 KB, as much as core 0 keeps for a Bluetooth LE host besides.
osc::Ring<Chunk, 16> to_ble;
osc::Ring<Name, 4> names;
std::atomic<bool> tcp_close_asked{false};

RadioStart radio_start;
std::atomic<bool> started{false};

/// The request from core 0: written by core 0 while idle, read by core 1
/// once it has taken it.
enum State : uint8_t { kIdle, kAsked, kTaken, kDone, kFailed };
std::atomic<uint8_t> state{kIdle};
Action asked_action = Action::SetNetwork;
std::string asked_ssid;
std::string asked_password;
constexpr uint32_t kAskFor = 5000;
std::atomic<bool> ble_close_asked{false};

}  // namespace

void post(HostMessage::Kind kind, Source source, std::string_view text, const char* level) {
  HostMessage message;
  message.kind = kind;
  message.source = source;
  message.level = level;
  message.length = static_cast<uint16_t>(std::min(text.size(), osc::kMaxLine));
  std::memcpy(message.text, text.data(), message.length);
  to_device.push(message);
}

namespace {

template <uint32_t N>
bool take_from(osc::Ring<Chunk, N>& ring, std::string& text) {
  Chunk chunk;
  if (!ring.pop(chunk)) return false;
  text.assign(chunk.data, chunk.length);
  return true;
}

template <uint32_t N>
void send_to(osc::Ring<Chunk, N>& ring, std::string_view text) {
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

void close_tcp() {
  tcp_close_asked = true;
}

void close_ble() {
  ble_close_asked = true;
}

bool take_tcp_close() {
  return tcp_close_asked.exchange(false);
}

bool take_ble_close() {
  return ble_close_asked.exchange(false);
}

const RadioStart& wait_for_start() {
  while (!started.load(std::memory_order_acquire)) delay(1);
  return radio_start;
}

void publish_start(const RadioStart& start) {
  radio_start = start;
  started.store(true, std::memory_order_release);
}

bool ask_device(Action action, std::string_view ssid, std::string_view password) {
  asked_action = action;
  asked_ssid.assign(ssid.data(), ssid.size());
  asked_password.assign(password.data(), password.size());
  state.store(kAsked, std::memory_order_release);
  const uint32_t since = millis();
  while (state.load(std::memory_order_acquire) == kAsked && millis() - since < kAskFor) delay(1);
  // Not taken in time: take it back, unless core 1 takes it just now.
  uint8_t expected = kAsked;
  if (state.compare_exchange_strong(expected, kIdle)) return false;
  uint8_t now;
  while ((now = state.load(std::memory_order_acquire)) == kTaken) delay(1);
  state.store(kIdle, std::memory_order_release);
  return now == kDone;
}

bool take_action(Action& action, std::string& ssid, std::string& password) {
  uint8_t expected = kAsked;
  if (!state.compare_exchange_strong(expected, kTaken)) return false;
  action = asked_action;
  ssid = asked_ssid;
  password = asked_password;
  return true;
}

void action_done(bool done) {
  state.store(done ? kDone : kFailed, std::memory_order_release);
}

bool post_name(const std::string& name) {
  Name message;
  message.length = static_cast<uint8_t>(std::min(name.size(), sizeof message.text));
  std::memcpy(message.text, name.data(), message.length);
  return names.push(message);
}

}  // namespace osc
