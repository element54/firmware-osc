// SPDX-License-Identifier: GPL-3.0-or-later

#include "network.hpp"

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <string>

#include "board.hpp"
#include "channels.hpp"
#include "flash_storage.hpp"
#include "osrp/button.hpp"
#include "osrp/device.hpp"
#include "osrp/paged_storage.hpp"
#include "tcp_link.hpp"
#if OSC_BLE
#include "../ble/ble.hpp"
#endif

#include <LEAmDNS.h>
#include <WebServer.h>
#include <WiFi.h>

namespace osc {

namespace {

constexpr uint32_t kJoinTimeoutMs = 20'000;
/// While it has not joined: how often it tries again, unless someone is on
/// the setup page or a Bluetooth host is connected (a try blocks core 0,
/// and with it Bluetooth's lines, for up to 20 s).
constexpr uint32_t kRetryMs = 30'000;
constexpr uint16_t kOsrpPort = 7350;
constexpr uint32_t kButtonEveryMs = 50;
constexpr uint32_t kRestartAfterMs = 1500;

/// The two sectors after the device's in the reserved area.
PicoFlash flash{3, 2};
osrp::PagedStorage settings{flash, {{"ssid", 1}, {"password", 1}}};

osrp::Identity me;
std::string host_name;
std::string ssid;
std::string password;
std::string device_name;
bool name_known = false;

WebServer setup_server(80);
bool access_point = false;
bool joined = false;
uint32_t trying_since = 0;
uint32_t last_attempt = 0;

MDNSResponder::hMDNSService service = nullptr;

osrp::Button button;
uint32_t last_button = 0;
uint32_t restart_at = 0;

void log(const char* level, const std::string& text) {
  post(HostMessage::Kind::Log, Source::Tcp, text, level);
}

std::string lower(std::string text) {
  std::transform(text.begin(), text.end(), text.begin(),
                 [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
  return text;
}

std::string instance_name(const std::string& name) {
  return name.empty() ? "OSRP " + me.uid : name;
}

// --- mDNS ------------------------------------------------------------------

void announce() {
  if (service != nullptr || !name_known) return;
  MDNS.begin(host_name.c_str());
  service = MDNS.addService(instance_name(device_name).c_str(), "osrp", "tcp", kOsrpPort);
  MDNS.addServiceTxt(service, "proto", osrp::Device::kProto);
  MDNS.addServiceTxt(service, "uid", me.uid.c_str());
  MDNS.addServiceTxt(service, "board", me.board.c_str());
  MDNS.addServiceTxt(service, "fw", me.firmware.c_str());
  if (!device_name.empty()) MDNS.addServiceTxt(service, "name", device_name.c_str());
}

void announce_name() {
  if (service == nullptr) return;
  MDNS.setServiceName(service, instance_name(device_name).c_str());
  MDNS.removeServiceTxt(service, "name");
  if (!device_name.empty()) MDNS.addServiceTxt(service, "name", device_name.c_str());
  MDNS.announce();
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

void send_page(int code, const std::string& html) {
  setup_server.send(code, "text/html", html.c_str(), html.size());
}

void show_form() {
  send_page(200, page("<p>Choose the Wi-Fi network this track controller joins.</p>"
                      "<form method=\"post\" action=\"/\"><label for=\"s\">Network (SSID)</label>"
                      "<input id=\"s\" name=\"ssid\" maxlength=\"32\" required value=\"" +
                      escape(ssid) +
                      "\"><label for=\"p\">Password</label>"
                      "<input id=\"p\" name=\"password\" type=\"password\" maxlength=\"63\">"
                      "<button type=\"submit\">Save and connect</button></form>"));
}

void save_form() {
  const std::string new_ssid = setup_server.arg("ssid").c_str();
  const std::string new_password = setup_server.arg("password").c_str();
  if (new_ssid.empty() || new_ssid.size() > 32 || new_password.size() > 63) {
    send_page(400, page("<p>SSID or password not valid.</p>"));
    return;
  }
  settings.save("ssid", new_ssid);
  settings.save("password", new_password);
  send_page(200, page("<p>Saved. The controller restarts and joins <b>" + escape(new_ssid) +
                      "</b>. If it cannot, this network comes back in a minute.</p>"));
  // After the answer has gone out.
  restart_at = millis() + kRestartAfterMs;
  if (restart_at == 0) restart_at = 1;
}

// --- Station and access point ---------------------------------------------

void open_access_point() {
  if (access_point) return;
  const std::string name = "OSC-" + me.uid.substr(me.uid.size() - 4);
  const IPAddress address(192, 168, 4, 1);
  WiFi.mode(ssid.empty() ? WIFI_AP : WIFI_AP_STA);
  WiFi.softAPConfig(address, address, IPAddress(255, 255, 255, 0));
  if (!WiFi.softAP(String(name.c_str()))) {
    log("error", "cannot open the setup access point");
    return;
  }
  access_point = true;
  setup_server.begin();
  log("warn", "setup access point " + name + " open");
}

void close_access_point() {
  if (!access_point) return;
  setup_server.stop();
  WiFi.disconnectAP();
  access_point = false;
}

/// Blocks until it has joined, or for up to 20 s.
void join() {
  WiFi.mode(access_point ? WIFI_AP_STA : WIFI_STA);
  WiFi.setHostname(host_name.c_str());
  WiFi.setTimeout(kJoinTimeoutMs);
  WiFi.beginNoBlock(ssid.c_str(), password.empty() ? nullptr : password.c_str());
  last_attempt = millis();
}

void wifi_step(uint32_t now) {
  if (ssid.empty()) return;
  const bool up = WiFi.status() == WL_CONNECTED && WiFi.localIP().isSet();
  if (up && !joined) {
    joined = true;
    log("warn", "joined " + ssid + " as " + WiFi.localIP().toString().c_str());
    close_access_point();
    if (service != nullptr) MDNS.notifyAPChange();
  } else if (!up && joined) {
    joined = false;
    trying_since = now;
    log("warn", "left " + ssid);
  }
  if (joined) return;
  if (!access_point && now - trying_since >= kJoinTimeoutMs) open_access_point();
#if OSC_BLE
  if (ble_connected()) return;
#endif
  if (now - last_attempt >= kRetryMs && (!access_point || WiFi.softAPgetStationNum() == 0)) {
    join();
  }
}

bool bootsel_pressed() {
  // Reading it makes the flash unreadable for a moment.
  FlashLock lock;
  return BOOTSEL;
}

/// A short press lets a Bluetooth host pair for two minutes; holding it
/// for 5 s forgets the network (and the Bluetooth bonds) and restarts.
void button_step(uint32_t now) {
  if (now - last_button < kButtonEveryMs) return;
  last_button = now;
  switch (button.update(bootsel_pressed(), time_us_64())) {
    case osrp::Button::Gesture::Short:
#if OSC_BLE
      ble_open_pairing();
      log("warn", "BOOTSEL pressed: Bluetooth pairing open for 2 minutes");
#endif
      break;
    case osrp::Button::Gesture::Long:
#if OSC_BLE
      log("warn", "BOOTSEL held: Wi-Fi settings and Bluetooth bonds forgotten");
      ble_forget_bonds();
#else
      log("warn", "BOOTSEL held: Wi-Fi settings forgotten");
#endif
      settings.erase("ssid");
      settings.erase("password");
      restart_at = now + 200;
      break;
    case osrp::Button::Gesture::None:
      break;
  }
}

}  // namespace

void start_network() {
  me = identity();
  button = osrp::Button(bootsel_pressed());
  host_name = "osrp-" + lower(me.uid);
  settings.load("ssid", ssid);
  settings.load("password", password);
  setup_server.on("/", HTTP_GET, show_form);
  setup_server.on("/", HTTP_POST, save_form);
  start_tcp();
  trying_since = millis();
  if (ssid.empty()) {
    open_access_point();
  } else {
    join();
  }
}

void network_step() {
  const uint32_t now = millis();
  wifi_step(now);
  if (take_name(device_name)) {
    name_known = true;
    announce_name();
#if OSC_BLE
    ble_set_name(device_name);
#endif
  }
  if (joined) announce();
  if (service != nullptr) MDNS.update();
  if (access_point) setup_server.handleClient();
  tcp_step();
#if OSC_BLE
  ble_step();
#endif
  button_step(now);
  if (restart_at != 0 && static_cast<int32_t>(millis() - restart_at) >= 0) rp2040.reboot();
}

}  // namespace osc
