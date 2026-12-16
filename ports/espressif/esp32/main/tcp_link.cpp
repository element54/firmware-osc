// SPDX-License-Identifier: MIT

#include <sys/socket.h>

#include <algorithm>
#include <cerrno>
#include <cstring>
#include <string>

#include "esp_log.h"
#include "esp_timer.h"
#include "ethernet.hpp"
#include "freertos/message_buffer.h"
#include "links.hpp"
#include "lwip/sockets.h"
#include "messages.hpp"
#include "osc/outbox.hpp"

namespace osc {

namespace {

constexpr const char* kTag = "osc-tcp";
/// One more than the core keeps (links.hpp).
constexpr int kSlots = kTcpConnections + 1;
/// Bytes of text in one message to the TCP task: whole lines (an OSRP line
/// has at most 255 bytes and its `\n`).
constexpr std::size_t kPiece = 256;
/// A message's head: the connection number and whether it is the first
/// piece of what the core handed on at once.
constexpr std::size_t kHead = sizeof(osc::ConnId) + 1;
/// A close request for every connection over Wi-Fi.
constexpr osc::ConnId kAllWifi = kNoConn;

/// What the core sends: messages of a head (`kHead`) and up to `kPiece`
/// bytes of whole lines, picked up by the TCP task. From the first message
/// that finds no room on, the rest of that output is dropped, so the host
/// sees no torn line and a gap only at the end, and asks for the events
/// again (OSRP section 4.4).
MessageBufferHandle_t outgoing;
/// Connection numbers to close, from the core; after `outgoing`.
QueueHandle_t closing;

/// Bytes waiting for a client that does not take them at once; more are
/// dropped (whole lines, none after the first left out of an output).
constexpr std::size_t kPendingMax = 4096;
/// A client that takes nothing of what waits for this long is dropped.
constexpr int64_t kStalledFor = 3'000'000;

struct Client {
  int fd = -1;
  osc::ConnId id = 0;
  LineSplitter lines;
  /// What the core sent and the socket has not taken yet.
  std::string pending;
  /// When the socket last took bytes, or `pending` began to fill.
  int64_t progress = 0;
  /// A line of the output being taken was left out: so is the rest of it.
  bool cut = false;
};

/// One per slot; in the TCP task only.
Client clients[kSlots];

void drop(Client& client) {
  if (client.fd < 0) return;
  close(client.fd);
  client.fd = -1;
  client.pending.clear();
  client.cut = false;
  // The core ignores it for a connection it closed itself.
  post(HostMessage::Kind::Closed, client.id);
}

/// Sends what waits for `client` as far as its socket takes it now, never
/// waiting: one host that does not read must not hold up the others.
void push(Client& client) {
  if (client.fd < 0 || client.pending.empty()) return;
  const int n = send(client.fd, client.pending.data(), client.pending.size(), MSG_DONTWAIT);
  if (n > 0) {
    client.pending.erase(0, static_cast<std::size_t>(n));
    client.progress = esp_timer_get_time();
  } else if (n < 0 && errno != EAGAIN && errno != EWOULDBLOCK) {
    drop(client);
    return;
  }
  if (!client.pending.empty() && esp_timer_get_time() - client.progress > kStalledFor) {
    ESP_LOGW(kTag, "a TCP host takes nothing: closed");
    drop(client);
  }
}

/// Hands what the core sent to the clients' queues.
void take_outgoing() {
  char message[kHead + kPiece];
  std::size_t n;
  while ((n = xMessageBufferReceive(outgoing, message, sizeof message, 0)) > kHead) {
    osc::ConnId id;
    std::memcpy(&id, message, sizeof id);
    const bool first = message[sizeof id] != 0;
    const std::string_view text(message + kHead, n - kHead);
    for (Client& client : clients) {
      if (client.fd < 0 || client.id != id) continue;
      if (first) client.cut = false;
      if (client.cut) continue;
      // A host that takes nothing gets no more: as many whole lines as fit.
      const std::size_t taken = osc::whole_lines(text, kPendingMax - client.pending.size());
      if (taken > 0 && client.pending.empty()) client.progress = esp_timer_get_time();
      client.pending.append(text.data(), taken);
      if (taken < text.size()) client.cut = true;
    }
  }
}

int listen_on(uint16_t port) {
  const int fd = socket(AF_INET, SOCK_STREAM, IPPROTO_IP);
  const int yes = 1;
  setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &yes, sizeof yes);
  sockaddr_in address = {};
  address.sin_family = AF_INET;
  address.sin_port = htons(port);
  address.sin_addr.s_addr = htonl(INADDR_ANY);
  if (bind(fd, reinterpret_cast<sockaddr*>(&address), sizeof address) != 0 ||
      listen(fd, 2) != 0) {
    ESP_LOGE(kTag, "cannot listen on port %u", port);
    close(fd);
    return -1;
  }
  return fd;
}

void tcp_task(void*) {
  const int server = listen_on(osc::kTcpPort);
  if (server < 0) vTaskDelete(nullptr);
  osc::ConnId next = 0;
  char buffer[256];

  for (;;) {
    fd_set readable;
    FD_ZERO(&readable);
    int highest = -1;
    Client* free_slot = nullptr;
    for (Client& client : clients) {
      if (client.fd >= 0) {
        FD_SET(client.fd, &readable);
        highest = std::max(highest, client.fd);
      } else if (free_slot == nullptr) {
        free_slot = &client;
      }
    }
    // Without a free slot, a new connection waits in the backlog until the
    // core has closed one.
    if (free_slot != nullptr) {
      FD_SET(server, &readable);
      highest = std::max(highest, server);
    }
    // Short, so what the core sends goes out soon.
    timeval wait = {0, 4000};
    const int ready = select(highest + 1, &readable, nullptr, nullptr, &wait);
    if (ready > 0 && free_slot != nullptr && FD_ISSET(server, &readable)) {
      const int accepted = accept(server, nullptr, nullptr);
      if (accepted >= 0) {
        const int yes = 1;
        setsockopt(accepted, IPPROTO_TCP, TCP_NODELAY, &yes, sizeof yes);
        free_slot->fd = accepted;
        free_slot->pending.clear();
        free_slot->cut = false;
        // The number says for good what the connection runs over.
        free_slot->id =
            static_cast<osc::ConnId>((over_ethernet(accepted) ? kEthConns : kWifiConns) + next);
        next = static_cast<osc::ConnId>((next + 1) % kConnsPerRange);
        free_slot->lines.reset(free_slot->id);
        post(HostMessage::Kind::Opened, free_slot->id);
      }
    }
    for (Client& client : clients) {
      if (ready <= 0 || client.fd < 0 || !FD_ISSET(client.fd, &readable)) continue;
      const int n = recv(client.fd, buffer, sizeof buffer, 0);
      if (n <= 0) {
        drop(client);
      } else {
        client.lines.feed(buffer, static_cast<std::size_t>(n));
      }
    }
    take_outgoing();
    for (Client& client : clients) push(client);
    osc::ConnId id;
    while (xQueueReceive(closing, &id, 0) == pdTRUE) {
      // The core sent what goes before the close before asking for it: so
      // it is in `outgoing` now, and goes out first, as far as the socket
      // takes it at once.
      take_outgoing();
      for (Client& client : clients) {
        if (client.fd < 0) continue;
        if (id == kAllWifi ? medium_of(client.id) != osc::Medium::Wifi : client.id != id) continue;
        push(client);
        drop(client);
      }
    }
  }
}

}  // namespace

void start_tcp() {
  outgoing = xMessageBufferCreate(8192);
  closing = xQueueCreate(8, sizeof(osc::ConnId));
  xTaskCreate(tcp_task, "osc-tcp", 4096, nullptr, 5, nullptr);
}

void tcp_close(osc::ConnId conn) {
  if (closing != nullptr) xQueueSend(closing, &conn, pdMS_TO_TICKS(20));
}

void tcp_close_wifi() {
  tcp_close(kAllWifi);
}

void tcp_send(osc::ConnId conn, std::string_view text) {
  if (outgoing == nullptr) return;
  char message[kHead + kPiece];
  std::memcpy(message, &conn, sizeof conn);
  message[sizeof conn] = 1;
  while (!text.empty()) {
    // Whole lines; a line longer than a piece (only plain text) cut short.
    const std::size_t n = osc::next_piece(text, message + kHead, kPiece);
    // A host that does not read loses what does not fit, and the rest of
    // this output with it.
    if (xMessageBufferSend(outgoing, message, kHead + n, 0) == 0) return;
    message[sizeof conn] = 0;
  }
}

}  // namespace osc
