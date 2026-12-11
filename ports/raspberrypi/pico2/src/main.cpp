// SPDX-License-Identifier: GPL-3.0-or-later
//
// OSC on the Raspberry Pi Pico 2 and Pico 2 W: the OSRP core in an Arduino
// loop, fed by the pin interrupts (edges stamped there) and the USB port.
// On the Pico 2 it is the only loop. On the Pico 2 W it runs on core 1,
// and core 0 runs Wi-Fi, TCP and mDNS (wifi/) and Bluetooth LE (ble/),
// which the Arduino-Pico core allows only there and which blocks for
// seconds while joining a network.

#include <string>

#include "board.hpp"
#include "flash_storage.hpp"
#include "osrp/device.hpp"
#include "osrp/links.hpp"
#include "osrp/paged_storage.hpp"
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

constexpr osrp::Links::Link kUsb = 1;
#if OSC_WIFI
constexpr osrp::Links::Link kTcp = 2;
#endif
#if OSC_BLE
constexpr osrp::Links::Link kBle = 3;
#endif

osrp::Micros now() {
  return time_us_64();
}

struct Core {
  PinHardware hardware;
  /// The first three sectors of the reserved area.
  PicoFlash flash{0, 3};
  osrp::PagedStorage storage{flash, {{"name", 1}, {"cfg", 2}}};
  osrp::Device device;
  /// Without Wi-Fi one link only, but the same rules as with more.
  osrp::Links links{device};
  UsbLines lines;
  std::string line;
#if OSC_WIFI
  /// The name core 0 announces by mDNS.
  std::string announced_name;
  bool name_posted = false;
#endif

  Core() : device(identity(), track_pins(), hardware, &storage) {}

  void flush() {
    const std::string output = device.take_output();
    if (output.empty()) return;
    if (links.active() == kUsb) usb_send(output);
#if OSC_WIFI
    if (links.active() == kTcp) tcp_send(output);
#endif
#if OSC_BLE
    if (links.active() == kBle) ble_send(output);
#endif
  }

  void begin() {
    device.begin(now());
  }

#if OSC_WIFI
  static osrp::Links::Link link_of(Source source) {
#if OSC_BLE
    if (source == Source::Ble) return kBle;
#endif
    (void)source;
    return kTcp;
  }

  void handle(const HostMessage& message) {
    const std::string_view text(message.text, message.length);
    const osrp::Links::Link link = link_of(message.source);
    switch (message.kind) {
      case HostMessage::Kind::Opened:
        // A new TCP connection, or a Bluetooth LE host that subscribed,
        // replaces whatever host was there.
        links.opened(link, now());
        break;
      case HostMessage::Kind::Closed:
        links.closed(link, now());
        break;
      case HostMessage::Kind::Line:
        links.receive(link, text, now());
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
      device.edge(edge.pin, edge.level != 0 ? osrp::Level::High : osrp::Level::Low, edge.at);
    }
    while (lines.next(line)) {
      links.receive(kUsb, line, now());
      flush();
    }
#if OSC_WIFI
    HostMessage message;
    while (take_host_message(message)) {
      handle(message);
      flush();
    }
#endif
    if (!usb_connected()) links.closed(kUsb, now());
    device.edges_lost(take_dropped_edges());
    device.poll(now());
    flush();
#if OSC_WIFI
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
#if OSC_BLE
  // First: joining a network blocks for up to 20 s.
  osc::start_ble();
#endif
  osc::start_network();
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
