// SPDX-License-Identifier: GPL-3.0-or-later
//
// OSC on the ESP32-C3 and ESP32-S3: the OSC core in one task, fed by the GPIO
// interrupt, USB Serial/JTAG, TCP and Bluetooth LE (see messages.hpp). It
// keeps the radio settings (osc::radio_settings) and switches the radios
// as osc::RadioPlan says.

#include <cstdarg>
#include <cstdio>
#include <algorithm>
#include <cstring>
#include <map>
#include <string>
#include <vector>

#include "ble.hpp"
#include "board.hpp"
#include "button.hpp"
#include "esp_log.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "links.hpp"
#include "messages.hpp"
#include "osc/device.hpp"
#include "osc/keep.hpp"
#include "osc/radios.hpp"
#include "osc/settings.hpp"
#include "ota.hpp"
#include "storage.hpp"
#include "wifi.hpp"

namespace osc {

Channels channels;

namespace {
/// Places in `channels.hosts` only connection changes may take: more than
/// twice the connections there can be (USB is polled, not posted).
constexpr UBaseType_t kReservedForLinks = 2 * (kTcpConnections + 1 + kBleLinks + 1) + 2;
constexpr UBaseType_t kHostQueue = 24 + kReservedForLinks;
}  // namespace

void post(HostMessage::Kind kind, osc::ConnId conn, std::string_view text, char level) {
  HostMessage message;
  message.kind = kind;
  message.conn = conn;
  message.level = level;
  message.length = static_cast<uint16_t>(std::min(text.size(), osc::kMaxLine));
  std::memcpy(message.text, text.data(), message.length);
  if (kind == HostMessage::Kind::Opened || kind == HostMessage::Kind::Closed) {
    // Never dropped, or the core would serve a connection that is gone (and
    // keep the radios off for its session) or ignore one that is open. In
    // the same queue as the lines, so that they keep their order.
    while (xQueueSend(channels.hosts, &message, pdMS_TO_TICKS(100)) != pdTRUE) {
      xTaskNotifyGive(channels.core);
    }
  } else {
    // Lines and logs leave room for connection changes; a host asks again.
    if (uxQueueSpacesAvailable(channels.hosts) <= kReservedForLinks) return;
    if (xQueueSend(channels.hosts, &message, 0) != pdTRUE) return;
  }
  xTaskNotifyGive(channels.core);
}

bool ask_core(DeviceRequest& request) {
  request.done = xSemaphoreCreateBinary();
  if (request.done == nullptr) return false;
  DeviceRequest* pointer = &request;
  if (xQueueSend(channels.requests, &pointer, pdMS_TO_TICKS(1000)) != pdTRUE) {
    vSemaphoreDelete(request.done);
    request.done = nullptr;
    return false;
  }
  xTaskNotifyGive(channels.core);
  xSemaphoreTake(request.done, portMAX_DELAY);
  vSemaphoreDelete(request.done);
  request.done = nullptr;
  return true;
}

void LineSplitter::feed(const char* data, std::size_t size) {
  reader_.feed(data, size,
               [this](std::string_view line) { post(HostMessage::Kind::Line, conn_, line); });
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
    post(HostMessage::Kind::Log, kNoConn, line, level);
  }
  return n;
}

/// What the device says about its settings (`SET END`).
class RadioSettings : public osc::SettingsPort {
 public:
  std::string refuse(const std::map<std::string, std::string>& after) override {
    return osc::refuse_radio_settings(after);
  }
};

/// The task that owns the device.
struct Core {
  const osc::Identity me;
  GpioHardware hardware;
  NvsStorage storage{"osc"};
  RadioSettings settings_port;
  /// Before the device, which keeps a pointer to it.
  OtaUpdater ota;
  osc::Device device;
  std::string announced_name;
  /// Whether the core knows the USB link as open.
  bool usb_open = false;
  /// The TCP connections and Bluetooth LE links open, oldest first.
  std::vector<osc::ConnId> open;
  /// When the setup page's change restarts the device; 0 for never.
  osc::Micros restart_at = 0;
  static constexpr osc::Micros kPageRestartDelay = 1'500'000;
  /// The radios the setting `radios` allows, and those on now.
  osc::Radios allowed;
  osc::Radios on;
  osc::RadioPlan plan;
  /// A new image on trial (rollback, ota.hpp) is kept when osc::KeepRule
  /// says so; until then every reset starts the old image again.
  bool on_trial = running_firmware_on_trial();
  osc::KeepRule keep_rule;
  /// A host was active once since the start (a rollback is told to it).
  bool reported = false;

  explicit Core(const osc::Identity& identity)
      : me(identity), device(me, track_pins(), hardware, storage, features()) {}

  osc::Features features() {
    osc::Features features;
    features.persist = true;
    features.settings = osc::radio_settings(true, true);
    features.settings_port = &settings_port;
    // Capability `update` only with a second app slot (partitions.csv).
    if (ota.available()) features.updater = &ota;
    return features;
  }

  static osc::Micros now() { return static_cast<osc::Micros>(esp_timer_get_time()); }

  const std::string& setting(const char* key) const {
    static const std::string none;
    const std::string* value = device.setting(key);
    return value != nullptr ? *value : none;
  }

  void forget(osc::ConnId conn) {
    open.erase(std::remove(open.begin(), open.end(), conn), open.end());
  }

  bool is_open(osc::ConnId conn) const {
    return std::find(open.begin(), open.end(), conn) != open.end();
  }

  /// Closes the TCP connection or Bluetooth LE link `conn`.
  static void close_link(osc::ConnId conn) {
    if (transport_of(conn) == osc::Transport::Tcp) tcp_close(conn);
    if (transport_of(conn) == osc::Transport::Ble) ble_disconnect(conn);
  }

  /// Whether the radio of `transport` is on now.
  bool radio_on(osc::Transport transport) const {
    return transport == osc::Transport::Tcp   ? on.wifi
           : transport == osc::Transport::Ble ? on.ble
                                              : true;
  }

  /// Ends `conn` at the port's side: the device forgets it, the link closes.
  void end(osc::ConnId conn) {
    device.closed(conn, now());
    forget(conn);
    close_link(conn);
  }

  /// Ends every connection over `transport` (its radio goes off): what
  /// they posted before is dropped, as for any connection not open.
  void end_all(osc::Transport transport) {
    const std::vector<osc::ConnId> all = open;
    for (osc::ConnId conn : all) {
      if (transport_of(conn) == transport) end(conn);
    }
  }

  void handle(const HostMessage& message) {
    // The plan as of the message before (e.g. a HELLO over USB just
    // taken): a connection over a radio it switches off is not served.
    switch_radios();
    const std::string_view text(message.text, message.length);
    switch (message.kind) {
      case HostMessage::Kind::Opened: {
        // A new TCP connection, or a Bluetooth LE host that subscribed:
        // it becomes active only with HELLO.
        const osc::Transport transport = transport_of(message.conn);
        if (!radio_on(transport)) {
          // Its radio went off meanwhile (osc::RadioPlan): not served.
          close_link(message.conn);
          break;
        }
        device.opened(message.conn, transport, now());
        open.push_back(message.conn);
        if (transport == osc::Transport::Tcp || transport == osc::Transport::Ble) {
          const auto count = std::count_if(open.begin(), open.end(), [transport](osc::ConnId conn) {
            return transport_of(conn) == transport;
          });
          const int kept = transport == osc::Transport::Tcp ? kTcpConnections : kBleLinks;
          // No room: the oldest connection that is not active goes, so the
          // session's host can always come back.
          if (count > kept) {
            if (const auto oldest = device.oldest_inactive(transport)) end(*oldest);
          }
        }
        break;
      }
      case HostMessage::Kind::Closed:
        // Not for a connection the core closed itself.
        if (is_open(message.conn)) {
          device.closed(message.conn, now());
          forget(message.conn);
        }
        break;
      case HostMessage::Kind::Line:
        if (message.conn == kUsbConn || is_open(message.conn)) {
          device.receive(message.conn, text, now());
        }
        break;
      case HostMessage::Kind::Log:
        device.log(level_name(message.level), std::string(text));
        break;
    }
  }

  /// Sends what the device has to send, then lets it go out.
  void send_out() {
    for (osc::ConnId ended : device.take_ended()) {
      // The session was resumed on another connection: the device closed
      // this one already.
      forget(ended);
      close_link(ended);
    }
    std::string output = device.take_output(kUsbConn);
    if (!output.empty()) usb_send(output);
    for (osc::ConnId conn : open) {
      output = device.take_output(conn);
      if (output.empty()) continue;
      if (transport_of(conn) == osc::Transport::Tcp) tcp_send(conn, output);
      if (transport_of(conn) == osc::Transport::Ble) ble_send(conn, output);
    }
  }

  [[noreturn]] void restart() {
    // Time for the response to go out first.
    for (int i = 0; i < 20; ++i) {
      ble_pump();
      vTaskDelay(pdMS_TO_TICKS(10));
    }
    restart_now();
  }

  /// Restarts with every output let go first, as after power-up: the
  /// relays on the Waveshare board's expander would keep their level
  /// through the restart otherwise.
  [[noreturn]] void restart_now() {
    release_outputs();
    esp_restart();
  }

  /// Keeps a new image on trial once osc::KeepRule says so (a host held a
  /// session 30 s without a break or a watchdog strike, or ended one with
  /// BYE); not at HELLO already, so that a firmware failing soon after
  /// still rolls back. Tried once: a failure is logged, the image rolls
  /// back at the next reset, and `OtaUpdater::begin` keeps refusing.
  void watch_trial() {
    if (!reported && device.active()) {
      reported = true;
      report_rollback();
    }
    if (!on_trial || !keep_rule.update(device, now())) return;
    on_trial = false;
    keep_running_firmware();
  }

  void flush() {
    watch_trial();
    send_out();
    // `RESTART`, or `UPDATE APPLY` (the new image is the one to start; the
    // device is in the safe state). `Bootloader` needs a capability this
    // port does not offer.
    const osc::Request request = device.take_request();
    if (request == osc::Request::Restart || request == osc::Request::Apply) restart();
  }

  /// A change at the device itself (messages.hpp).
  void carry_out(DeviceRequest& request) {
    switch (request.kind) {
      case DeviceRequest::Kind::WifiNetwork: {
        const std::map<std::string, std::string> after = {
            {osc::kWifiSsid, request.ssid}, {osc::kWifiPassword, request.password}};
        request.why = osc::refuse_radio_settings(after);
        request.ok = request.why.empty() &&
                     device.change({{osc::kWifiSsid, request.ssid},
                                    {osc::kWifiPassword, request.password}},
                                   now());
        if (!request.ok && request.why.empty()) request.why = "Network or password not valid";
        // After the page has gone out.
        if (request.ok) restart_at = now() + kPageRestartDelay;
        break;
      }
      case DeviceRequest::Kind::Reset: {
        std::vector<std::pair<std::string, std::string>> defaults;
        for (const osc::Setting& setting : osc::radio_settings(true, true)) {
          defaults.emplace_back(setting.key, setting.initial);
        }
        request.ok = device.change(defaults, now());
        request.ok = device.clear_key() && request.ok;
        ble_forget_bonds();
        if (!request.ok) ESP_LOGE(kTag, "could not reset everything");
        break;
      }
    }
    if (request.done != nullptr) xSemaphoreGive(request.done);
    send_out();
    if (request.kind == DeviceRequest::Kind::Reset) restart();
  }

  /// Earlier firmware kept the Wi-Fi network in an NVS namespace of its
  /// own; it moves into the settings once, and the device restarts so that
  /// they are in force.
  void move_old_network() {
    std::string ssid, password;
    if (!old_network(ssid, password)) return;
    // A password the settings would refuse (1 to 7 bytes; WPA2 never took
    // it either) drops the old network.
    const bool moved =
        setting(osc::kWifiSsid).empty() &&
        osc::refuse_radio_settings({{osc::kWifiPassword, password}}).empty() &&
        device.change({{osc::kWifiSsid, ssid}, {osc::kWifiPassword, password}}, now());
    forget_old_network();
    if (moved) {
      ESP_LOGW(kTag, "Wi-Fi network moved into the settings");
      restart_now();
    }
  }

  /// Switches the radios as osc::RadioPlan says.
  void switch_radios() {
    const osc::Radios want = plan.update(allowed, device.holder(), now());
    if (want.wifi != on.wifi) {
      on.wifi = want.wifi;
      if (!on.wifi) end_all(osc::Transport::Tcp);
      wifi_power(on.wifi);
    }
    if (want.ble != on.ble) {
      on.ble = want.ble;
      if (!on.ble) end_all(osc::Transport::Ble);
      ble_power(on.ble);
    }
  }

  void run() {
    device.begin(now());
    move_old_network();
    // Off for good with the setting `radios`: never started. USB always
    // works.
    allowed = osc::allowed_radios(setting(osc::kRadios));
    on = allowed;
    announced_name = device.name();
    if (allowed.wifi) {
      start_wifi(me, announced_name, setting(osc::kWifiSsid), setting(osc::kWifiPassword));
      start_tcp();
    }
    if (allowed.ble) start_ble(me, announced_name);
    start_usb();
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
      // Links on these edges (a chaos button) switch in poll(): at once,
      // before host lines and changes at the device, which may wait for
      // the flash.
      device.poll(now());
      // The USB link is open while a host polls the port.
      if (usb_connected() != usb_open) {
        usb_open = !usb_open;
        if (usb_open) {
          device.opened(kUsbConn, osc::Transport::Serial, now());
        } else {
          device.closed(kUsbConn, now());
        }
      }
      HostMessage message;
      while (xQueueReceive(channels.hosts, &message, 0) == pdTRUE) {
        handle(message);
        flush();
      }
      DeviceRequest* request;
      while (xQueueReceive(channels.requests, &request, 0) == pdTRUE) carry_out(*request);
      device.poll(now());
      flush();
      if (restart_at != 0 && now() >= restart_at) restart();
      switch_radios();
      ble_pump();
      if (device.name() != announced_name) {
        announced_name = device.name();
        if (allowed.wifi) announce_name(announced_name);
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
  channels.hosts = xQueueCreate(kHostQueue, sizeof(HostMessage));
  channels.requests = xQueueCreate(2, sizeof(DeviceRequest*));
  esp_log_set_vprintf(forward_log);
  esp_log_level_set("osc", ESP_LOG_INFO);
  esp_log_level_set("osc-wifi", ESP_LOG_INFO);
  esp_log_level_set("osc-tcp", ESP_LOG_INFO);
  esp_log_level_set("osc-ble", ESP_LOG_INFO);
  esp_log_level_set("osc-ota", ESP_LOG_INFO);
  // Above Wi-Fi's helpers, below the Wi-Fi driver itself.
  xTaskCreate(core_task, "osc-core", 8192, nullptr, 10, &channels.core);
}
