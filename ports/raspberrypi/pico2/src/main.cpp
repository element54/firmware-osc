// SPDX-License-Identifier: GPL-3.0-or-later
//
// OSC on the Raspberry Pi Pico 2 and Pico 2 W: the OSC core in an Arduino
// loop, fed by the pin interrupts (edges stamped there) and the USB port.
// On the Pico 2 it is the only loop. On the Pico 2 W it runs on core 1,
// and core 0 runs Wi-Fi, TCP and mDNS (wifi/) and Bluetooth LE (ble/),
// which the Arduino-Pico core allows only there and which blocks for
// seconds while joining a network.

#include <cstddef>
#include <iterator>
#include <map>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "board.hpp"
#include "flash_storage.hpp"
#include "osc/button.hpp"
#include "osc/device.hpp"
#include "osc/keep.hpp"
#include "osc/line_reader.hpp"
#include "osc/paged_storage.hpp"
#include "osc/radios.hpp"
#include "osc/settings.hpp"
#include "updater.hpp"
#include "usb_link.hpp"
#if OSC_WIFI
#include "wifi/channels.hpp"
#include "wifi/network.hpp"
#endif
#if OSC_BLE
#include "ble/ble.hpp"
#endif

#include <Arduino.h>

namespace osc {

namespace {

/// Long enough for a flash write (the watchdog is fed before each erase);
/// the loop otherwise comes round within milliseconds.
constexpr uint32_t kWatchdogMs = 1000;
/// After `RESTART`: time for the response to reach the host over every
/// link (TCP and Bluetooth LE send it from core 0).
constexpr osc::Micros kRestartAfter = 500'000;

#if !OSC_WIFI
/// How often the BOOTSEL button is read.
constexpr osc::Micros kButtonEvery = 50'000;
#endif

/// The USB link; core 0 numbers the TCP connections and Bluetooth LE
/// links from 2 (wifi/channels.hpp).
constexpr osc::ConnId kUsb = 1;
#if OSC_WIFI
/// TCP connections the device keeps (section 3: at least two).
constexpr std::size_t kTcpKept = 2;
/// Bluetooth LE links at once (MAX_NR_HCI_CONNECTIONS of Arduino-Pico's
/// BTstack, built into its library: no third link to make room with).
constexpr std::size_t kBleLinks = 2;
/// While both links are taken, the oldest one that is not active goes
/// this long after it opened, so that a host whose link broke unnoticed
/// gets a slot to resume its session at least this often (a stranger who
/// reconnects at once may still take it first).
constexpr osc::Micros kBleCrowdedFor = 10'000'000;
#endif

osc::Micros now() {
  return time_us_64();
}

#if OSC_WIFI
/// The Pico 2 W's settings: its radios and the Wi-Fi network.
std::vector<osc::Setting> settings() {
#if OSC_BLE
  return osc::radio_settings(true, true);
#else
  return osc::radio_settings(true, false);
#endif
}

class RadioSettings : public osc::SettingsPort {
 public:
  std::string refuse(const std::map<std::string, std::string>& after) override {
    return osc::refuse_radio_settings(after);
  }
};
#endif

struct Core {
  PinHardware hardware;
  /// Before the device, which takes it in its features.
  PicoUpdater updater;
  /// The first five sectors of the reserved area (flash_storage.hpp).
  PicoFlash flash{0, 5};
  osc::PagedStorage storage{flash, {{"name", 1}, {"cfg", 2}, {"settings", 1}, {"key", 1}}};
#if OSC_WIFI
  RadioSettings radio_settings;
#endif
  osc::Device device;
  /// The host's lines over USB.
  osc::LineReader lines;
  /// Whether the core knows the USB link as open.
  bool usb_open = false;
  std::string line;
  /// When to restart after `RESTART` or `UPDATE APPLY`; 0 for not.
  osc::Micros restart_at = 0;
  /// Into the new image (`UPDATE APPLY`).
  bool apply = false;
  /// Whether confirming firmware started on trial was tried.
  bool confirm_tried = false;
  /// When firmware on trial is kept.
  osc::KeepRule keep_rule;
#if !OSC_WIFI
  /// BOOTSEL (on the Pico 2 W core 0 reads it, wifi/network.cpp).
  osc::Button button{bootsel_pressed()};
  osc::Micros button_at = 0;
#endif
#if OSC_WIFI
  /// The radios the setting `radios` allows, and those on now.
  osc::Radios allowed;
  osc::RadioPlan plan;
  /// What the plan has on now.
  osc::Radios on;
  /// The connections open on core 0, and what they run over.
  std::map<osc::ConnId, Source> links;
  /// When each Bluetooth LE link opened.
  std::map<osc::ConnId, osc::Micros> ble_opened;
  /// The name core 0 announces by mDNS.
  std::string announced_name;
  bool name_posted = false;
#endif

  Core() : device(identity(), track_pins(), hardware, storage, features()) {}

  osc::Features features() {
    osc::Features features;
    features.persist = true;
    // With it AUTH and KEY (over USB), and the key in sector 4.
    if (updater.start()) features.updater = &updater;
#if OSC_WIFI
    features.settings = settings();
    features.settings_port = &radio_settings;
#endif
    return features;
  }

  void flush() {
#if OSC_WIFI
    // Connections the device ended: the session was resumed on another.
    for (osc::ConnId ended : device.take_ended()) {
      const auto link = links.find(ended);
      if (link == links.end()) continue;
      close_link(link->second, ended);
      links.erase(link);
    }
#endif
    std::string output = device.take_output(kUsb);
    if (!output.empty()) usb_send(output);
#if OSC_WIFI
    for (const auto& [id, source] : links) {
      output = device.take_output(id);
      if (!output.empty()) send(source, id, output);
    }
#endif
  }

  void begin() {
    device.begin(now());
#if OSC_WIFI
    move_old_network();
    allowed = osc::allowed_radios(*device.setting(osc::kRadios));
    follow_plan();
    RadioStart start;
    start.wifi = allowed.wifi;
    start.ble = allowed.ble;
    start.ssid = *device.setting(osc::kWifiSsid);
    start.password = *device.setting(osc::kWifiPassword);
    publish_start(start);
#endif
  }

#if !OSC_WIFI
  static bool bootsel_pressed() {
    // Reading it makes the flash unreadable for a moment.
    FlashLock lock;
    return BOOTSEL;
  }

  /// BOOTSEL held 5 s clears a forgotten key (section 7.2 of OSRP).
  void button_step() {
    if (now() - button_at < kButtonEvery) return;
    button_at = now();
    if (button.update(bootsel_pressed(), now()) != osc::Button::Gesture::Long) return;
    const bool cleared = device.clear_key();
    device.log(cleared ? "warn" : "error",
               cleared ? "BOOTSEL held: key cleared" : "BOOTSEL held: the key could not be cleared");
    flush();
  }
#endif

  /// Firmware started on trial after an update (try before you buy) is
  /// kept once the core's KeepRule says it works: a host held a session
  /// with it for 30 s without a break and without a watchdog strike, or
  /// ended a session cleanly with BYE. Until then any restart starts the
  /// old firmware again, and UPDATE BEGIN is refused.
  void confirm() {
    if (confirm_tried || !updater.on_trial()) return;
    if (!keep_rule.update(device, now())) return;
    confirm_tried = true;
    const bool kept = updater.confirm();
    // The boot ROM stops the watchdog.
    rp2040.wdt_begin(kWatchdogMs);
    device.log(kept ? "info" : "error",
               kept ? "new firmware kept" : "cannot keep the new firmware: the old one starts next");
    flush();
  }

#if OSC_WIFI
  /// Firmware before the settings kept the Wi-Fi network in sectors 3
  /// ("ssid") and 4 ("password") of the reserved area, where `settings`
  /// and `key` are now. The key is always 64 hex digits, a password from
  /// the old setup page at most 63 bytes: such a value there is the old
  /// network, moved into the settings once, and the board restarts with
  /// it. (The settings, unlike an old SSID, always end with a line end.)
  void move_old_network() {
    std::string password;
    if (!storage.load("key", password) || password.size() == 64) return;
    std::string ssid;
    const bool old_ssid =
        storage.load("settings", ssid) && ssid.find('\n') == std::string::npos;
    bool moved = false;
    if (old_ssid && !ssid.empty() &&
        osc::refuse_radio_settings({{osc::kWifiPassword, password}}).empty()) {
      moved = device.change({{osc::kWifiSsid, ssid}, {osc::kWifiPassword, password}}, now());
    }
    if (old_ssid && !moved) storage.erase("settings");
    storage.erase("key");
    if (moved) reboot();
  }

  /// What core 0 asked for the setup page or the BOOTSEL button.
  bool carry_out(Action action, const std::string& ssid, const std::string& password) {
    switch (action) {
      case Action::SetNetwork:
        return device.change({{osc::kWifiSsid, ssid}, {osc::kWifiPassword, password}}, now());
      case Action::Reset: {
        const bool changed = device.change({{osc::kRadios, settings().front().initial},
                                            {osc::kWifiSsid, ""},
                                            {osc::kWifiPassword, ""}},
                                           now());
        const bool cleared = device.clear_key();
        return changed && cleared;
      }
    }
    return false;
  }
#endif

#if OSC_WIFI
  /// One TCP connection more than the device keeps: the oldest that is
  /// not active goes.
  void make_room() {
    std::size_t tcp = 0;
    for (const auto& link : links) tcp += link.second == Source::Tcp ? 1 : 0;
    if (tcp <= kTcpKept) return;
    const std::optional<osc::ConnId> oldest = device.oldest_inactive(osc::Transport::Tcp);
    if (!oldest) return;
    device.closed(*oldest, now());
    links.erase(*oldest);
    close_link(Source::Tcp, *oldest);
  }

  /// Both Bluetooth LE links taken: the oldest that is not active (a
  /// stranger, or a host only asking INFO) goes kBleCrowdedFor after it
  /// opened, so a slot comes free for the session's host. TCP does this
  /// at once with a slot more (make_room); BTstack has none.
  void make_ble_room() {
    for (auto it = ble_opened.begin(); it != ble_opened.end();) {
      it = links.count(it->first) != 0 ? std::next(it) : ble_opened.erase(it);
    }
    if (ble_opened.size() < kBleLinks) return;
    const std::optional<osc::ConnId> oldest = device.oldest_inactive(osc::Transport::Ble);
    if (!oldest) return;
    const auto opened = ble_opened.find(*oldest);
    if (opened == ble_opened.end() || now() - opened->second < kBleCrowdedFor) return;
    device.closed(*oldest, now());
    links.erase(*oldest);
    ble_opened.erase(opened);
    close_link(Source::Ble, *oldest);
  }

  static bool radio_on(const osc::Radios& radios, Source source) {
    return source == Source::Tcp ? radios.wifi : radios.ble;
  }

  /// HW-15: while a host holds a session, the radios it does not use are
  /// off, and back 30 s after it ends. Core 0 switches them, but it may be
  /// blocked for seconds (joining a network) while BTstack goes on taking
  /// links in its interrupt: so the device itself drops every connection
  /// over a radio that is off, here, before it takes any line from core 0.
  void follow_plan() {
    on = plan.update(allowed, device.holder(), now());
    want_radios(on);
    for (auto link = links.begin(); link != links.end();) {
      if (radio_on(on, link->second)) {
        ++link;
        continue;
      }
      device.closed(link->first, now());
      close_link(link->second, link->first);
      link = links.erase(link);
    }
  }

  void handle(const HostMessage& message) {
    const std::string_view text(message.text, message.length);
    const osc::ConnId id = message.conn;
    // A HELLO just taken (over USB, say) may have switched a radio off.
    follow_plan();
    switch (message.kind) {
      case HostMessage::Kind::Opened:
        // Over a radio that is off: refused, and its lines go nowhere (the
        // device does not know the connection).
        if (!radio_on(on, message.source)) {
          close_link(message.source, id);
          break;
        }
        // A new TCP connection, or a Bluetooth LE host that subscribed:
        // it becomes active only with a valid HELLO.
        device.opened(id, message.source == Source::Tcp ? osc::Transport::Tcp : osc::Transport::Ble,
                      now());
        links[id] = message.source;
        if (message.source == Source::Tcp) make_room();
        if (message.source == Source::Ble) ble_opened[id] = now();
        break;
      case HostMessage::Kind::Closed:
        device.closed(id, now());
        links.erase(id);
        break;
      case HostMessage::Kind::Line:
        device.receive(id, text, now());
        break;
      case HostMessage::Kind::Log:
        device.log(message.level, std::string(text));
        break;
    }
  }
#endif

  void step() {
    Edge edge;
    while (take_edge(edge)) {
      device.edge(edge.pin, edge.level != 0 ? osc::Level::High : osc::Level::Low, edge.at);
    }
    // Inputs and their links at once, before host lines that may take long
    // (storing in flash): a chaos button does not wait for them.
    device.poll(now());
    // The USB link is open while TinyUSB is ready.
    if (usb_connected() != usb_open) {
      usb_open = !usb_open;
      if (usb_open) {
        device.opened(kUsb, osc::Transport::Serial, now());
      } else {
        device.closed(kUsb, now());
      }
    }
    while (lines.next_line(Serial, line)) {
      device.receive(kUsb, line, now());
      flush();
    }
#if OSC_WIFI
    HostMessage message;
    while (take_host_message(message)) {
      handle(message);
      flush();
    }
    Action action;
    std::string ssid;
    std::string password;
    if (take_action(action, ssid, password)) action_done(carry_out(action, ssid, password));
#endif
    device.edges_lost(take_dropped_edges());
    device.poll(now());
    flush();
    // The device is in the safe state already; no bootloader.
    const osc::Request request = device.take_request();
    if ((request == osc::Request::Restart || request == osc::Request::Apply) && restart_at == 0) {
      restart_at = now() + kRestartAfter;
      apply = request == osc::Request::Apply;
    }
    if (restart_at != 0 && now() >= restart_at) {
      if (apply) updater.restart_into_image();
      reboot();
    }
    confirm();
#if !OSC_WIFI
    button_step();
#endif
#if OSC_WIFI
    follow_plan();
    make_ble_room();
    if ((!name_posted || device.name() != announced_name) && post_name(device.name())) {
      announced_name = device.name();
      name_posted = true;
    }
#endif
  }
};

Core* core = nullptr;

void start_core() {
  rp2040.wdt_begin(kWatchdogMs);
  start_usb();
  core = new Core();
  core->begin();
}

void step_core() {
  rp2040.wdt_reset();
  core->step();
}

}  // namespace

}  // namespace osc

#if OSC_WIFI

// Each core gets a stack of 8 KB, rather than half of core 0's 8 KB each.
bool core1_separate_stack = true;

void setup() {
  // The radio settings live in the device, which core 1 starts.
  const osc::RadioStart& start = osc::wait_for_start();
#if OSC_BLE
  // First: joining a network blocks for up to 20 s.
  if (start.ble) osc::start_ble();
#endif
  osc::start_network(start);
}

void loop() {
  osc::network_step();
}

void setup1() {
  osc::start_core();
}

void loop1() {
  osc::step_core();
}

#else

void setup() {
  osc::start_core();
}

void loop() {
  osc::step_core();
}

#endif
