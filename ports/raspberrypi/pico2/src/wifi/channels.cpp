// SPDX-License-Identifier: MIT

#include "channels.hpp"

#include <algorithm>
#include <atomic>
#include <cstring>
#include <deque>

#include "osc/outbox.hpp"
#include "osc/ring.hpp"

#include <Arduino.h>

namespace osc {

namespace {

/// Whole lines of the device's output, the first chunk of each text it
/// handed on marked.
struct Chunk {
  osc::ConnId conn;
  bool first;
  uint16_t length;
  char data[256];
};

struct Close {
  Transport transport;
  osc::ConnId conn;
};

struct Name {
  uint8_t length;
  char text[osc::Device::kMaxName];
};

osc::Ring<HostMessage, 16> to_device;
/// 8 KB, as much as the ESP32 port keeps for a TCP host.
osc::Ring<Chunk, 32> to_tcp;
/// 4 KB, as much as core 0 keeps for a Bluetooth LE link besides.
osc::Ring<Chunk, 16> to_ble;
osc::Ring<Close, 16> closes;
osc::Ring<Name, 4> names;
std::atomic<uint32_t> next_conn{0};
/// On core 0: what did not fit in `to_device` yet.
std::deque<HostMessage> backlog;
/// Lines and log messages waiting there at most; connection changes always
/// wait (core 0 has at most five connections, each opening and closing).
constexpr std::size_t kMaxBacklog = 16;
std::atomic<bool> wifi_wanted{true};
std::atomic<bool> ble_wanted{true};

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

}  // namespace

osc::ConnId new_conn_id() {
  constexpr uint32_t kFirst = 2;
  constexpr uint32_t kCount = 0x10000 - kFirst;
  return static_cast<osc::ConnId>(kFirst + next_conn.fetch_add(1) % kCount);
}

void post(HostMessage::Kind kind, Transport transport, osc::ConnId conn, std::string_view text,
          const char* level) {
  HostMessage message;
  message.kind = kind;
  message.transport = transport;
  message.conn = conn;
  message.level = level;
  message.length = static_cast<uint16_t>(std::min(text.size(), osc::kMaxLine));
  std::memcpy(message.text, text.data(), message.length);
  flush_posts();
  if (backlog.empty() && to_device.push(message)) return;
  // A full ring: a connection change waits, never dropped (else the device
  // would keep a dead connection active, or ignore a live one); lines and
  // log messages wait behind it to keep their order, as far as there is
  // room.
  const bool change = kind == HostMessage::Kind::Opened || kind == HostMessage::Kind::Closed;
  if (change || backlog.size() < kMaxBacklog) backlog.push_back(message);
}

void flush_posts() {
  while (!backlog.empty() && to_device.push(backlog.front())) backlog.pop_front();
}

namespace {

template <uint32_t N>
bool take_from(osc::Ring<Chunk, N>& ring, osc::ConnId& conn, std::string& text, bool& first) {
  Chunk chunk;
  if (!ring.pop(chunk)) return false;
  conn = chunk.conn;
  first = chunk.first;
  text.assign(chunk.data, chunk.length);
  return true;
}

/// Hands on `text` in chunks of whole lines, so a chunk dropped leaves no
/// torn line; from the first chunk that finds no room on, the rest of
/// `text` is dropped.
template <uint32_t N>
void send_to(osc::Ring<Chunk, N>& ring, osc::ConnId conn, std::string_view text) {
  bool first = true;
  while (!text.empty()) {
    Chunk chunk;
    chunk.conn = conn;
    chunk.first = first;
    std::size_t taken = osc::whole_lines(text, sizeof chunk.data);
    std::size_t length = taken;
    std::memcpy(chunk.data, text.data(), length);
    if (taken == 0) {
      // A line longer than a chunk can only be plain text (a log message;
      // an OSRP line has at most 255 bytes and its `\n`): cut short.
      const std::size_t end = text.find('\n');
      taken = end == std::string_view::npos ? text.size() : end + 1;
      length = std::min(taken, sizeof chunk.data - 1);
      std::memcpy(chunk.data, text.data(), length);
      chunk.data[length++] = '\n';
    }
    chunk.length = static_cast<uint16_t>(length);
    if (!ring.push(chunk)) return;
    text.remove_prefix(taken);
    first = false;
  }
}

}  // namespace

void post_log(const char* level, std::string_view text) {
  post(HostMessage::Kind::Log, Transport::Tcp, 0, text, level);
}

bool take_tcp_output(osc::ConnId& conn, std::string& text) {
  bool first = false;
  return take_from(to_tcp, conn, text, first);
}

bool take_ble_output(osc::ConnId& conn, std::string& text, bool& first) {
  return take_from(to_ble, conn, text, first);
}

bool take_close(Transport& transport, osc::ConnId& conn) {
  Close close;
  if (!closes.pop(close)) return false;
  transport = close.transport;
  conn = close.conn;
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

void send(Transport transport, osc::ConnId conn, std::string_view text) {
  if (transport == Transport::Tcp) {
    send_to(to_tcp, conn, text);
  } else {
    send_to(to_ble, conn, text);
  }
}

void close_link(Transport transport, osc::ConnId conn) {
  // The ring has room for more than core 0 keeps connections.
  closes.push(Close{transport, conn});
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

osc::Radios wanted_radios() {
  return osc::Radios{wifi_wanted.load(), ble_wanted.load()};
}

void want_radios(osc::Radios radios) {
  wifi_wanted.store(radios.wifi);
  ble_wanted.store(radios.ble);
}

bool post_name(const std::string& name) {
  Name message;
  message.length = static_cast<uint8_t>(std::min(name.size(), sizeof message.text));
  std::memcpy(message.text, name.data(), message.length);
  return names.push(message);
}

}  // namespace osc
