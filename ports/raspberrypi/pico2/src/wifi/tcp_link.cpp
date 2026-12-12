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
/// The two the device keeps, and one more until core 1 has closed the
/// oldest that is not active. A host beyond waits in lwIP's backlog.
constexpr int kSlots = 3;
/// How long a host may take nothing before it is dropped.
constexpr uint32_t kSendTimeoutMs = 1000;
/// What waits for a host, at most; more is dropped (a torn line fails its
/// checksum, events are asked for again).
constexpr std::size_t kMaxPending = 8192;

struct Slot {
  WiFiClient client;
  osc::ConnId id = 0;
  osc::LineReader lines;
  /// What the device sent, not yet taken by the host.
  std::string pending;
  std::size_t pending_at = 0;
  uint32_t last_progress = 0;
};

WiFiServer server(kPort);
Slot slots[kSlots];

Slot* slot_of(osc::ConnId id) {
  for (Slot& slot : slots) {
    if (slot.id != 0 && slot.id == id) return &slot;
  }
  return nullptr;
}

void drop(Slot& slot, bool tell) {
  if (slot.id == 0) return;
  slot.client.stop();
  if (tell) post(HostMessage::Kind::Closed, Source::Tcp, slot.id);
  slot.id = 0;
  slot.pending.clear();
  slot.pending_at = 0;
}

void accept() {
  Slot* free = nullptr;
  for (Slot& slot : slots) {
    if (slot.id == 0) free = &slot;
  }
  if (free == nullptr) return;
  WiFiClient accepted = server.accept();
  if (!accepted) return;
  free->client = accepted;
  free->client.setNoDelay(true);
  free->id = new_conn_id();
  free->lines.clear();
  free->last_progress = millis();
  // It becomes active only with a valid HELLO.
  post(HostMessage::Kind::Opened, Source::Tcp, free->id);
}

void receive(Slot& slot) {
  uint8_t buffer[256];
  while (slot.client.available() > 0) {
    const int n = slot.client.read(buffer, sizeof buffer);
    if (n <= 0) break;
    const osc::ConnId id = slot.id;
    slot.lines.feed(reinterpret_cast<const char*>(buffer), static_cast<std::size_t>(n),
                    [id](std::string_view line) { post(HostMessage::Kind::Line, Source::Tcp, id, line); });
  }
}

void take_output() {
  osc::ConnId conn = 0;
  std::string text;
  while (take_tcp_output(conn, text)) {
    Slot* slot = slot_of(conn);
    // Nobody to send it to any more, or a host that takes nothing.
    if (slot == nullptr || slot->pending.size() - slot->pending_at + text.size() > kMaxPending) {
      continue;
    }
    if (slot->pending_at == slot->pending.size()) {
      slot->pending.clear();
      slot->pending_at = 0;
      slot->last_progress = millis();
    }
    slot->pending += text;
  }
}

void send(Slot& slot) {
  while (slot.pending_at < slot.pending.size()) {
    const int room = slot.client.availableForWrite();
    if (room <= 0) {
      if (millis() - slot.last_progress > kSendTimeoutMs) drop(slot, true);
      return;
    }
    const std::size_t n =
        std::min(slot.pending.size() - slot.pending_at, static_cast<std::size_t>(room));
    slot.client.write(reinterpret_cast<const uint8_t*>(slot.pending.data() + slot.pending_at), n);
    slot.pending_at += n;
    slot.last_progress = millis();
  }
}

}  // namespace

void start_tcp() {
  server.begin();
  server.setNoDelay(true);
}

void tcp_step() {
  accept();
  take_output();
  for (Slot& slot : slots) {
    if (slot.id == 0) continue;
    receive(slot);
    if (!slot.client.connected()) {
      drop(slot, true);
      continue;
    }
    send(slot);
  }
}

void tcp_close(osc::ConnId conn) {
  // What the device sent before it ended the connection goes first, as far
  // as lwIP takes it now (the rest of what lwIP holds goes out before the
  // FIN).
  take_output();
  Slot* slot = slot_of(conn);
  if (slot == nullptr) return;
  send(*slot);
  // The device has forgotten it already.
  drop(*slot, false);
}

void tcp_close_all() {
  for (Slot& slot : slots) drop(slot, true);
}

}  // namespace osc
