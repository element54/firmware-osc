// SPDX-License-Identifier: GPL-3.0-or-later

#include "network.hpp"

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <string>

#include "board.hpp"
#include "channels.hpp"
#include "flash_storage.hpp"
#include "osc/button.hpp"
#include "osc/device.hpp"
#include "osc/name.hpp"
#include "osc/settings.hpp"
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

osc::Identity me;
/// Whether the setting `radios` has Wi-Fi on.
bool wifi_enabled = false;
/// Whether it is on now (osc::RadioPlan: off while a host holds the
/// device over USB or Bluetooth LE).
bool wifi_on = true;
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

osc::Button button;
uint32_t last_button = 0;
uint32_t restart_at = 0;

void log(const char* level, const std::string& text) {
  post_log(level, text);
}

std::string lower(std::string text) {
  std::transform(text.begin(), text.end(), text.begin(),
                 [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
  return text;
}

// --- mDNS ------------------------------------------------------------------

void announce() {
  if (service != nullptr || !name_known) return;
  MDNS.begin(host_name.c_str());
  service = MDNS.addService(osc::instance_name(me.uid, device_name).c_str(), "osrp", "tcp",
                            kOsrpPort);
  MDNS.addServiceTxt(service, "proto", osc::Device::kProto);
  MDNS.addServiceTxt(service, "uid", me.uid.c_str());
  MDNS.addServiceTxt(service, "board", me.board.c_str());
  MDNS.addServiceTxt(service, "fw", me.firmware.c_str());
  if (!device_name.empty()) MDNS.addServiceTxt(service, "name", device_name.c_str());
}

void announce_name() {
  if (service == nullptr) return;
  MDNS.setServiceName(service, osc::instance_name(me.uid, device_name).c_str());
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
                      "<small>Empty for an open network, else 8 to 63 characters.</small>"
                      "<button type=\"submit\">Save and connect</button></form>"));
}

void save_form() {
  const std::string new_ssid = setup_server.arg("ssid").c_str();
  const std::string new_password = setup_server.arg("password").c_str();
  const std::string why = osc::refuse_radio_settings({{osc::kWifiPassword, new_password}});
  if (new_ssid.empty() || new_ssid.size() > 32 || new_password.size() > 63 || !why.empty()) {
    send_page(400, page("<p>SSID or password not valid" +
                        (why.empty() ? std::string() : ": " + escape(why)) + ".</p>"));
    return;
  }
  // A change at the device itself: no proof, as with the button.
  if (!ask_device(Action::SetNetwork, new_ssid, new_password)) {
    send_page(500, page("<p>The network could not be saved.</p>"));
    return;
  }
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

/// Off: no station, no access point, no TCP, no mDNS, so nobody reaches
/// the device over Wi-Fi. On again: as at start, the join tried from
/// wifi_step (not while a Bluetooth host is connected).
void wifi_switch(bool on, uint32_t now) {
  if (on == wifi_on) return;
  wifi_on = on;
  if (on) {
    log("info", "Wi-Fi on again");
    trying_since = now;
    last_attempt = now - kRetryMs;
    if (ssid.empty()) open_access_point();
    return;
  }
  log("info", "Wi-Fi off while a host holds the device");
  tcp_close_all();
  if (service != nullptr) {
    MDNS.end();
    service = nullptr;
  }
  close_access_point();
  WiFi.disconnect();
  joined = false;
}

bool bootsel_pressed() {
  // Reading it makes the flash unreadable for a moment.
  FlashLock lock;
  return BOOTSEL;
}

/// A short press lets a Bluetooth host pair for two minutes; holding it
/// for 5 s forgets the network, switches every radio on again, clears the
/// key, forgets the Bluetooth bonds and restarts.
void button_step(uint32_t now) {
  if (now - last_button < kButtonEveryMs) return;
  last_button = now;
  switch (button.update(bootsel_pressed(), time_us_64())) {
    case osc::Button::Gesture::Short:
#if OSC_BLE
      ble_open_pairing();
      log("warn", "BOOTSEL pressed: Bluetooth pairing open for 2 minutes");
#endif
      break;
    case osc::Button::Gesture::Long: {
      const bool reset = ask_device(Action::Reset);
#if OSC_BLE
      ble_forget_bonds();
#endif
      log(reset ? "warn" : "error",
          reset ? "BOOTSEL held: Wi-Fi network, radios, key and Bluetooth bonds reset"
                : "BOOTSEL held: the settings or the key could not be reset");
      restart_at = now + 200;
      if (restart_at == 0) restart_at = 1;
      break;
    }
    case osc::Button::Gesture::None:
      break;
  }
}

}  // namespace

void start_network(const RadioStart& start) {
  me = identity();
  button = osc::Button(bootsel_pressed());
  host_name = "osrp-" + lower(me.uid);
  wifi_enabled = start.wifi;
  if (!wifi_enabled) return;
  ssid = start.ssid;
  password = start.password;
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
  const osc::Radios wanted = wanted_radios();
  if (wifi_enabled) wifi_switch(wanted.wifi, now);
#if OSC_BLE
  ble_switch(wanted.ble);
#endif
  if (wifi_enabled && wifi_on) wifi_step(now);
  if (take_name(device_name)) {
    name_known = true;
    announce_name();
#if OSC_BLE
    ble_set_name(device_name);
#endif
  }
  if (wifi_enabled && wifi_on) {
    if (joined) announce();
    if (service != nullptr) MDNS.update();
    if (access_point) setup_server.handleClient();
    tcp_step();
  }
#if OSC_BLE
  // Again: joining above may have blocked for seconds, while a host took
  // a session (core 1 drops the connections of a radio that is off anyway).
  ble_switch(wanted_radios().ble);
  ble_step();
#endif
  // Connections the device ended; tcp_close and ble_close send what the
  // device sent before, as far as the link takes it at once.
  Source source = Source::Tcp;
  osc::ConnId conn = 0;
  while (take_close(source, conn)) {
    if (source == Source::Tcp) tcp_close(conn);
#if OSC_BLE
    if (source == Source::Ble) ble_close(conn);
#endif
  }
  flush_posts();
  button_step(now);
  if (restart_at != 0 && static_cast<int32_t>(millis() - restart_at) >= 0) reboot();
}

}  // namespace osc
