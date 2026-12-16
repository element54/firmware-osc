// SPDX-License-Identifier: MIT

#include "tcp_link.hpp"

#include <algorithm>
#include <cstdint>
#include <string>

#include "channels.hpp"
#include "osc/line_reader.hpp"
#include "osc/outbox.hpp"

#include <WiFi.h>

namespace osc {

namespace {

/// The two the device keeps, and one more until core 1 has closed the
/// oldest that is not active. A host beyond waits in lwIP's backlog.
constexpr int kSlots = 3;
/// How long a host may take nothing before it is dropped, as on the ESP32.
constexpr uint32_t kSendTimeoutMs = 3000;
/// What waits for a host, at most; more is dropped, whole lines only and
/// none after the first left out of a text (events are asked for again).
constexpr std::size_t kMaxPending = 8192;

struct Slot {
  WiFiClient client;
  osc::ConnId id = 0;
  osc::LineReader lines;
  /// What the device sent, not yet taken by the host.
  std::string pending;
  std::size_t pending_at = 0;
  uint32_t last_progress = 0;
  /// A line of the text being taken was left out: so is the rest of it.
  bool cut = false;
};

WiFiServer server(osc::kTcpPort);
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
  if (tell) post(HostMessage::Kind::Closed, Transport::Tcp, slot.id);
  slot.id = 0;
  slot.pending.clear();
  slot.pending_at = 0;
  slot.cut = false;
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
  free->cut = false;
  free->last_progress = millis();
  // It becomes active only with a valid HELLO.
  post(HostMessage::Kind::Opened, Transport::Tcp, free->id);
}

void receive(Slot& slot) {
  uint8_t buffer[256];
  while (slot.client.available() > 0) {
    const int n = slot.client.read(buffer, sizeof buffer);
    if (n <= 0) break;
    const osc::ConnId id = slot.id;
    slot.lines.feed(reinterpret_cast<const char*>(buffer), static_cast<std::size_t>(n),
                    [id](std::string_view line) { post(HostMessage::Kind::Line, Transport::Tcp, id, line); });
  }
}

/// As many whole lines of each text the device handed on as fit, none
/// after the first left out: the host sees a gap only at the end and asks
/// for the events again.
void take_output() {
  osc::ConnId conn = 0;
  std::string text;
  bool first = false;
  while (take_tcp_output(conn, text, first)) {
    Slot* slot = slot_of(conn);
    // Nobody to send it to any more.
    if (slot == nullptr) continue;
    if (first) slot->cut = false;
    if (slot->cut) continue;
    if (slot->pending_at == slot->pending.size()) {
      slot->pending.clear();
      slot->pending_at = 0;
      slot->last_progress = millis();
    }
    // A host that takes nothing gets no more.
    const std::size_t room = kMaxPending - (slot->pending.size() - slot->pending_at);
    const std::size_t n = osc::whole_lines(text, room);
    slot->pending.append(text, 0, n);
    if (n < text.size()) slot->cut = true;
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
