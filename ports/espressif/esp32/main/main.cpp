// SPDX-License-Identifier: GPL-3.0-or-later
//
// OSC on the ESP32-C3 and ESP32-S3: the OSC core in one task, fed by the GPIO
// interrupt, USB Serial/JTAG, TCP and Bluetooth LE (see messages.hpp).

#include <cstdarg>
#include <cstdio>
#include <algorithm>
#include <cstring>
#include <string>

#include "ble.hpp"
#include "board.hpp"
#include "button.hpp"
#include "esp_log.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "links.hpp"
#include "messages.hpp"
#include "osc/device.hpp"
#include "storage.hpp"
#include "wifi.hpp"

namespace osc {

Channels channels;

void post(HostMessage::Kind kind, Source source, std::string_view text, char level) {
  HostMessage message;
  message.kind = kind;
  message.source = source;
  message.level = level;
  message.length = static_cast<uint16_t>(std::min(text.size(), osc::kMaxLine));
  std::memcpy(message.text, text.data(), message.length);
  if (xQueueSend(channels.hosts, &message, 0) == pdTRUE) xTaskNotifyGive(channels.core);
}

void LineSplitter::feed(const char* data, std::size_t size) {
  reader_.feed(data, size,
               [this](std::string_view line) { post(HostMessage::Kind::Line, source_, line); });
}

namespace {

constexpr const char* kTag = "osc";

const char* level_name(char level) {
  switch (level) {
    case 'E': return "error";
    case 'W': return "warn";
    case 'I': return "info";
    default: return "debug";
  }
}

/// ESP-IDF's log messages ("W (1234) tag: text") become OSRP log lines.
int forward_log(const char* format, va_list args) {
  char text[osc::kMaxLine];
  int n = std::vsnprintf(text, sizeof text, format, args);
  if (n <= 0) return n;
  std::string_view line(text, std::min<std::size_t>(static_cast<std::size_t>(n), sizeof text - 1));
  while (!line.empty() && (line.back() == '\n' || line.back() == '\r')) line.remove_suffix(1);
  const char level = line.empty() ? 'D' : line[0];
  // Without the level and the time.
  const std::size_t close = line.find(") ");
  if (close != std::string_view::npos && close < 16) line.remove_prefix(close + 2);
  if (!line.empty() && channels.hosts != nullptr && channels.core != nullptr) {
    post(HostMessage::Kind::Log, Source::None, line, level);
  }
  return n;
}

/// The task that owns the device.
struct Core {
  GpioHardware hardware;
  NvsStorage storage{"osc"};
  osc::Device device;
  std::string announced_name;
  /// Whether the core knows the USB link as open.
  bool usb_open = false;

  explicit Core(const osc::Identity& identity)
      : device(identity, track_pins(), hardware, storage, features()) {}

  static osc::Features features() {
    osc::Features features;
    features.persist = true;
    return features;
  }

  static osc::Micros now() { return static_cast<osc::Micros>(esp_timer_get_time()); }

  static osc::ConnId id_of(Source source) { return static_cast<osc::ConnId>(source); }

  static osc::Transport transport_of(Source source) {
    return source == Source::Tcp   ? osc::Transport::Tcp
           : source == Source::Ble ? osc::Transport::Ble
                                   : osc::Transport::Serial;
  }

  void handle(const HostMessage& message) {
    const std::string_view text(message.text, message.length);
    switch (message.kind) {
      case HostMessage::Kind::Opened:
        // A new TCP connection, or a Bluetooth LE host that subscribed:
        // it takes over only with HELLO.
        device.opened(id_of(message.source), transport_of(message.source), now());
        break;
      case HostMessage::Kind::Closed:
        device.closed(id_of(message.source), now());
        break;
      case HostMessage::Kind::Line:
        device.receive(id_of(message.source), text, now());
        break;
      case HostMessage::Kind::Log:
        device.log(level_name(message.level), std::string(text));
        break;
    }
  }

  void flush() {
    // Connections the core ended: another host took over.
    for (osc::ConnId ended : device.take_ended()) {
      if (ended == id_of(Source::Tcp)) tcp_close();
      if (ended == id_of(Source::Ble)) ble_disconnect();
    }
    std::string output = device.take_output(id_of(Source::Usb));
    if (!output.empty()) usb_send(output);
    output = device.take_output(id_of(Source::Tcp));
    if (!output.empty()) tcp_send(output);
    output = device.take_output(id_of(Source::Ble));
    if (!output.empty()) ble_send(output);
    if (device.take_request() == osc::Request::Restart) {
      // Time for the response to go out first.
      vTaskDelay(pdMS_TO_TICKS(200));
      esp_restart();
    }
  }

  void run() {
    device.begin(now());
    announced_name = device.name();
    start_wifi(identity(), announced_name);
    start_ble(identity(), announced_name);
    start_usb();
    start_tcp();
    start_button();
    ESP_LOGW(kTag, "OSC %s ready, %u bytes of heap free", device.name().c_str(),
             static_cast<unsigned>(esp_get_free_heap_size()));
    for (;;) {
      ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(5));
      EdgeMessage edge;
      while (xQueueReceive(channels.edges, &edge, 0) == pdTRUE) {
        device.edge(edge.pin, edge.level != 0 ? osc::Level::High : osc::Level::Low,
                    static_cast<osc::Micros>(edge.at));
      }
      device.edges_lost(take_dropped_edges());
      // The USB link is open while a host polls the port.
      if (usb_connected() != usb_open) {
        usb_open = !usb_open;
        if (usb_open) {
          device.opened(id_of(Source::Usb), osc::Transport::Serial, now());
        } else {
          device.closed(id_of(Source::Usb), now());
        }
      }
      HostMessage message;
      while (xQueueReceive(channels.hosts, &message, 0) == pdTRUE) {
        handle(message);
        flush();
      }
      device.poll(now());
      flush();
      ble_pump();
      if (device.name() != announced_name) {
        announced_name = device.name();
        announce_name(announced_name);
        ble_set_name(announced_name);
      }
    }
  }
};

void core_task(void*) {
  // Built here, in the task's own stack and on the heap, not at start-up.
  auto* core = new Core(identity());
  core->run();
}

}  // namespace

}  // namespace osc

extern "C" void app_main() {
  using namespace osc;
  init_nvs();
  channels.edges = xQueueCreate(256, sizeof(EdgeMessage));
  channels.hosts = xQueueCreate(24, sizeof(HostMessage));
  esp_log_set_vprintf(forward_log);
  esp_log_level_set("osc", ESP_LOG_INFO);
  esp_log_level_set("osc-wifi", ESP_LOG_INFO);
  esp_log_level_set("osc-tcp", ESP_LOG_INFO);
  esp_log_level_set("osc-ble", ESP_LOG_INFO);
  // Above Wi-Fi's helpers, below the Wi-Fi driver itself.
  xTaskCreate(core_task, "osc-core", 8192, nullptr, 10, &channels.core);
}
