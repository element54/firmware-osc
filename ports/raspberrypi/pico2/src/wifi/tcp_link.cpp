// SPDX-License-Identifier: GPL-3.0-or-later

#include "tcp_link.hpp"

#include <algorithm>
#include <cstdint>
#include <string>

#include "channels.hpp"
#include "osc/line_reader.hpp"

#include <WiFi.h>

namespace osc {

namespace {

constexpr uint16_t kPort = 7350;
/// How long a host may take nothing before it is dropped.
constexpr uint32_t kSendTimeoutMs = 1000;

WiFiServer server(kPort);
WiFiClient client;
bool connected = false;
osc::LineReader lines;

/// What the device sent, not yet taken by the host.
std::string pending;
std::size_t pending_at = 0;
uint32_t last_progress = 0;

void drop() {
  if (!connected) return;
  client.stop();
  connected = false;
  post(HostMessage::Kind::Closed, Source::Tcp);
}

void receive() {
  uint8_t buffer[256];
  while (client.available() > 0) {
    const int n = client.read(buffer, sizeof buffer);
    if (n <= 0) break;
    lines.feed(reinterpret_cast<const char*>(buffer), static_cast<std::size_t>(n),
               [](std::string_view line) { post(HostMessage::Kind::Line, Source::Tcp, line); });
  }
}

void send() {
  for (;;) {
    if (pending_at == pending.size()) {
      if (!take_tcp_output(pending)) return;
      pending_at = 0;
      last_progress = millis();
    }
    if (!connected) {
      // Nobody to send it to.
      pending_at = pending.size();
      continue;
    }
    const int room = client.availableForWrite();
    if (room <= 0) {
      if (millis() - last_progress > kSendTimeoutMs) drop();
      return;
    }
    const std::size_t n = std::min(pending.size() - pending_at, static_cast<std::size_t>(room));
    client.write(reinterpret_cast<const uint8_t*>(pending.data() + pending_at), n);
    pending_at += n;
    last_progress = millis();
  }
}

}  // namespace

void start_tcp() {
  server.begin();
  server.setNoDelay(true);
}

void tcp_step() {
  WiFiClient accepted = server.accept();
  if (accepted) {
    drop();
    client = accepted;
    client.setNoDelay(true);
    connected = true;
    // Bytes the device still sends to the old host may reach the new one;
    // a torn line fails its checksum and is dropped there.
    lines.clear();
    post(HostMessage::Kind::Opened, Source::Tcp);
  }
  if (connected) {
    receive();
    if (!client.connected()) drop();
  }
  if (take_tcp_close()) drop();
  send();
}

}  // namespace osc
