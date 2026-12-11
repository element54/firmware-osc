// SPDX-License-Identifier: GPL-3.0-or-later

#include "wifi.hpp"

#include <algorithm>
#include <atomic>
#include <cctype>
#include <cstring>
#include <mutex>

#include "esp_event.h"
#include "esp_http_server.h"
#include "esp_log.h"
#include "esp_netif.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "esp_wifi.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "links.hpp"
#include "mdns.h"
#include "messages.hpp"
#include "osc/name.hpp"
#include "storage.hpp"

namespace osc {

namespace {

constexpr const char* kTag = "osc-wifi";
constexpr int64_t kJoinTimeout = 20'000'000;
constexpr uint16_t kOsrpPort = 7350;

osc::Identity me;
std::string ssid;
std::string password;
std::string device_name;
std::mutex name_lock;

esp_timer_handle_t join_timer;
httpd_handle_t setup_server;
std::atomic<bool> access_point{false};
std::atomic<bool> announced{false};
std::atomic<bool> started{false};
/// Off while osc::RadioPlan wants Wi-Fi off.
std::atomic<bool> powered{false};

std::string lower(std::string text) {
  std::transform(text.begin(), text.end(), text.begin(),
                 [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
  return text;
}

// --- mDNS ------------------------------------------------------------------

void announce() {
  if (announced.exchange(true)) return;
  std::string name;
  {
    std::lock_guard<std::mutex> guard(name_lock);
    name = device_name;
  }
  mdns_init();
  mdns_hostname_set(("osrp-" + lower(me.uid)).c_str());
  const std::string instance = osc::instance_name(me.uid, name);
  mdns_instance_name_set(instance.c_str());
  mdns_txt_item_t txt[] = {
      {"proto", osc::Device::kProto},
      {"uid", me.uid.c_str()},
      {"board", me.board.c_str()},
      {"fw", me.firmware.c_str()},
      {"name", name.c_str()},
  };
  const std::size_t count = name.empty() ? 4 : 5;
  mdns_service_add(instance.c_str(), "_osrp", "_tcp", kOsrpPort, txt, count);
}

// --- The setup page --------------------------------------------------------

std::string escape(const std::string& text) {
  std::string out;
  for (char c : text) {
    switch (c) {
      case '&': out += "&amp;"; break;
      case '<': out += "&lt;"; break;
      case '>': out += "&gt;"; break;
      case '"': out += "&quot;"; break;
      default: out += c;
    }
  }
  return out;
}

std::string page(const std::string& body) {
  return "<!DOCTYPE html><html><head><meta charset=\"utf-8\">"
         "<meta name=\"viewport\" content=\"width=device-width,initial-scale=1\">"
         "<title>OSC setup</title><style>body{font-family:sans-serif;max-width:28em;"
         "margin:2em auto;padding:0 1em}label{display:block;margin:1em 0 .3em}"
         "input{width:100%;padding:.5em;box-sizing:border-box}button{margin-top:1.5em;"
         "padding:.6em 1.2em}small{color:#666}</style></head><body><h1>OSC</h1>" +
         body + "<p><small>uid " + me.uid + " &middot; " + escape(me.board) + " &middot; " +
         escape(me.firmware) + "</small></p></body></html>";
}

esp_err_t show_form(httpd_req_t* request) {
  const std::string html = page(
      "<p>Choose the Wi-Fi network this track controller joins.</p>"
      "<form method=\"post\" action=\"/\"><label for=\"s\">Network (SSID)</label>"
      "<input id=\"s\" name=\"ssid\" maxlength=\"32\" required value=\"" +
      escape(ssid) +
      "\"><label for=\"p\">Password</label>"
      "<input id=\"p\" name=\"password\" type=\"password\" minlength=\"8\" maxlength=\"63\">"
      "<small>Empty for an open network, else 8 to 63 characters.</small>"
      "<button type=\"submit\">Save and connect</button></form>");
  httpd_resp_set_type(request, "text/html");
  return httpd_resp_send(request, html.c_str(), static_cast<ssize_t>(html.size()));
}

int hex_digit(char c) {
  if (c >= '0' && c <= '9') return c - '0';
  if (c >= 'a' && c <= 'f') return c - 'a' + 10;
  if (c >= 'A' && c <= 'F') return c - 'A' + 10;
  return -1;
}

/// The value of `key` in an `application/x-www-form-urlencoded` body.
std::string form_value(const std::string& body, const std::string& key) {
  std::size_t start = 0;
  while (start <= body.size()) {
    std::size_t end = body.find('&', start);
    if (end == std::string::npos) end = body.size();
    const std::string pair = body.substr(start, end - start);
    const std::size_t eq = pair.find('=');
    if (eq != std::string::npos && pair.substr(0, eq) == key) {
      std::string value;
      for (std::size_t i = eq + 1; i < pair.size(); ++i) {
        if (pair[i] == '+') {
          value += ' ';
        } else if (pair[i] == '%' && i + 2 < pair.size() && hex_digit(pair[i + 1]) >= 0 &&
                   hex_digit(pair[i + 2]) >= 0) {
          value += static_cast<char>(hex_digit(pair[i + 1]) * 16 + hex_digit(pair[i + 2]));
          i += 2;
        } else {
          value += pair[i];
        }
      }
      return value;
    }
    start = end + 1;
  }
  return {};
}

void restart(void*) {
  esp_restart();
}

esp_err_t save_form(httpd_req_t* request) {
  std::string body;
  char buffer[128];
  while (body.size() < 512) {
    const int n = httpd_req_recv(request, buffer, sizeof buffer);
    if (n == HTTPD_SOCK_ERR_TIMEOUT) continue;
    if (n <= 0) break;
    body.append(buffer, static_cast<std::size_t>(n));
  }
  // A change at the device itself, as the BOOT button's: no proof, so
  // whoever joins the setup access point can choose the network.
  DeviceRequest change;
  change.kind = DeviceRequest::Kind::WifiNetwork;
  change.ssid = form_value(body, "ssid");
  change.password = form_value(body, "password");
  if (change.ssid.empty()) {
    httpd_resp_send_err(request, HTTPD_400_BAD_REQUEST, "No network given");
    return ESP_FAIL;
  }
  if (!ask_core(change) || !change.ok) {
    const std::string why = change.why.empty() ? "Not saved" : change.why;
    httpd_resp_send_err(request, HTTPD_400_BAD_REQUEST, why.c_str());
    return ESP_FAIL;
  }
  const std::string new_ssid = change.ssid;
  const std::string html = page("<p>Saved. The controller restarts and joins <b>" +
                                escape(new_ssid) +
                                "</b>. If it cannot, this network comes back in a minute.</p>");
  httpd_resp_set_type(request, "text/html");
  httpd_resp_send(request, html.c_str(), static_cast<ssize_t>(html.size()));
  // After the answer has gone out.
  esp_timer_create_args_t args = {};
  args.callback = restart;
  args.name = "osc-restart";
  esp_timer_handle_t timer;
  esp_timer_create(&args, &timer);
  esp_timer_start_once(timer, 1'500'000);
  return ESP_OK;
}

void start_setup_page() {
  if (setup_server != nullptr) return;
  httpd_config_t config = HTTPD_DEFAULT_CONFIG();
  // Few people at a time; the sockets are shared with TCP (sdkconfig).
  config.max_open_sockets = 3;
  if (httpd_start(&setup_server, &config) != ESP_OK) return;
  httpd_uri_t form = {};
  form.uri = "/";
  form.method = HTTP_GET;
  form.handler = show_form;
  httpd_register_uri_handler(setup_server, &form);
  httpd_uri_t save = {};
  save.uri = "/";
  save.method = HTTP_POST;
  save.handler = save_form;
  httpd_register_uri_handler(setup_server, &save);
}

void stop_setup_page() {
  if (setup_server == nullptr) return;
  httpd_stop(setup_server);
  setup_server = nullptr;
}

// --- Station and access point ---------------------------------------------

void open_access_point() {
  if (access_point.exchange(true)) return;
  const std::string name = "OSC-" + me.uid.substr(me.uid.size() - 4);
  wifi_config_t config = {};
  std::memcpy(config.ap.ssid, name.data(), name.size());
  config.ap.ssid_len = static_cast<uint8_t>(name.size());
  config.ap.channel = 1;
  config.ap.authmode = WIFI_AUTH_OPEN;
  config.ap.max_connection = 2;
  esp_wifi_set_mode(ssid.empty() ? WIFI_MODE_AP : WIFI_MODE_APSTA);
  esp_wifi_set_config(WIFI_IF_AP, &config);
  start_setup_page();
  ESP_LOGW(kTag, "setup access point %s open", name.c_str());
}

void close_access_point() {
  if (!access_point.exchange(false)) return;
  stop_setup_page();
  esp_wifi_set_mode(WIFI_MODE_STA);
}

void join_timed_out(void*) {
  if (powered.load()) open_access_point();
}

void on_event(void*, esp_event_base_t base, int32_t id, void* data) {
  // Stopping on purpose (osc::RadioPlan): no joining, no access point.
  if (!powered.load()) return;
  if (base == WIFI_EVENT && id == WIFI_EVENT_STA_START) {
    esp_wifi_connect();
  } else if (base == WIFI_EVENT && id == WIFI_EVENT_STA_DISCONNECTED) {
    if (!esp_timer_is_active(join_timer)) esp_timer_start_once(join_timer, kJoinTimeout);
    esp_wifi_connect();
  } else if (base == IP_EVENT && id == IP_EVENT_STA_GOT_IP) {
    auto* got = static_cast<ip_event_got_ip_t*>(data);
    ESP_LOGW(kTag, "joined %s as " IPSTR, ssid.c_str(), IP2STR(&got->ip_info.ip));
    esp_timer_stop(join_timer);
    close_access_point();
    announce();
  }
}

}  // namespace

void start_wifi(const osc::Identity& identity, const std::string& name, const std::string& network,
                const std::string& secret) {
  me = identity;
  device_name = name;
  ssid = network;
  password = secret;

  esp_netif_init();
  esp_event_loop_create_default();
  esp_netif_t* station = esp_netif_create_default_wifi_sta();
  esp_netif_create_default_wifi_ap();
  esp_netif_set_hostname(station, ("osrp-" + lower(me.uid)).c_str());
  wifi_init_config_t init = WIFI_INIT_CONFIG_DEFAULT();
  esp_wifi_init(&init);
  esp_wifi_set_storage(WIFI_STORAGE_RAM);
  esp_event_handler_register(WIFI_EVENT, ESP_EVENT_ANY_ID, on_event, nullptr);
  esp_event_handler_register(IP_EVENT, IP_EVENT_STA_GOT_IP, on_event, nullptr);
  esp_timer_create_args_t timer = {};
  timer.callback = join_timed_out;
  timer.name = "osc-join";
  esp_timer_create(&timer, &join_timer);
  started = true;
  wifi_power(true);
}

void wifi_power(bool on) {
  if (!started.load() || powered.exchange(on) == on) return;
  if (!on) {
    ESP_LOGI(kTag, "Wi-Fi off");
    esp_timer_stop(join_timer);
    tcp_close_all();
    // The setup page stays up, unreachable without the radio: stopping it
    // waits for its task, which may be waiting for this one (ask_core).
    access_point = false;
    esp_wifi_stop();
    return;
  }
  if (ssid.empty()) {
    esp_wifi_set_mode(WIFI_MODE_AP);
    esp_wifi_start();
    open_access_point();
  } else {
    wifi_config_t config = {};
    std::memcpy(config.sta.ssid, ssid.data(), std::min(ssid.size(), sizeof config.sta.ssid));
    std::memcpy(config.sta.password, password.data(),
                std::min(password.size(), sizeof config.sta.password - 1));
    esp_wifi_set_mode(WIFI_MODE_STA);
    esp_wifi_set_config(WIFI_IF_STA, &config);
    // Joins at WIFI_EVENT_STA_START; mDNS announces again once joined.
    esp_wifi_start();
    esp_timer_stop(join_timer);
    esp_timer_start_once(join_timer, kJoinTimeout);
  }
  // Passes must not wait for the radio to wake up.
  esp_wifi_set_ps(WIFI_PS_NONE);
  ESP_LOGI(kTag, "Wi-Fi on");
}

bool wifi_running() {
  return started.load() && powered.load();
}

bool old_network(std::string& old_ssid, std::string& old_password) {
  NvsStorage old("wifi");
  if (!old.load("ssid", old_ssid)) return false;
  if (!old.load("password", old_password)) old_password.clear();
  return true;
}

void forget_old_network() {
  NvsStorage old("wifi");
  old.erase("ssid");
  old.erase("password");
}

void announce_name(const std::string& name) {
  {
    std::lock_guard<std::mutex> guard(name_lock);
    device_name = name;
  }
  if (!announced) return;
  const std::string instance = osc::instance_name(me.uid, name);
  mdns_instance_name_set(instance.c_str());
  mdns_service_instance_name_set("_osrp", "_tcp", instance.c_str());
  if (name.empty()) {
    mdns_service_txt_item_remove("_osrp", "_tcp", "name");
  } else {
    mdns_service_txt_item_set("_osrp", "_tcp", "name", name.c_str());
  }
}

}  // namespace osc
