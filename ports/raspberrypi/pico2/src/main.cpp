// SPDX-License-Identifier: GPL-3.0-or-later
//
// OSC on the Raspberry Pi Pico 2 and Pico 2 W: the OSC core in an Arduino
// loop, fed by the pin interrupts (edges stamped there) and the USB port.
// On the Pico 2 it is the only loop. On the Pico 2 W it runs on core 1,
// and core 0 runs Wi-Fi, TCP and mDNS (wifi/) and Bluetooth LE (ble/),
// which the Arduino-Pico core allows only there and which blocks for
// seconds while joining a network.

#include <string>

#include "board.hpp"
#include "flash_storage.hpp"
#include "osc/device.hpp"
#include "osc/paged_storage.hpp"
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

/// The device's connections.
constexpr osc::ConnId kUsb = 1;
#if OSC_WIFI
constexpr osc::ConnId kTcp = 2;
#endif
#if OSC_BLE
constexpr osc::ConnId kBle = 3;
#endif

osc::Micros now() {
  return time_us_64();
}

struct Core {
  PinHardware hardware;
  /// The first three sectors of the reserved area.
  PicoFlash flash{0, 3};
  osc::PagedStorage storage{flash, {{"name", 1}, {"cfg", 2}}};
  osc::Device device;
  UsbLines lines;
  /// Whether the core knows the USB link as open.
  bool usb_open = false;
  std::string line;
  /// When to restart after `RESTART`; 0 for not.
  osc::Micros restart_at = 0;
#if OSC_WIFI
  /// The name core 0 announces by mDNS.
  std::string announced_name;
  bool name_posted = false;
#endif

  Core() : device(identity(), track_pins(), hardware, storage, features()) {}

  static osc::Features features() {
    osc::Features features;
    features.persist = true;
    return features;
  }

  void flush() {
#if OSC_WIFI
    // Connections the device ended: another host took over.
    for (osc::ConnId ended : device.take_ended()) {
      if (ended == kTcp) close_tcp();
#if OSC_BLE
      if (ended == kBle) close_ble();
#endif
    }
#endif
    std::string output = device.take_output(kUsb);
    if (!output.empty()) usb_send(output);
#if OSC_WIFI
    output = device.take_output(kTcp);
    if (!output.empty()) tcp_send(output);
#endif
#if OSC_BLE
    output = device.take_output(kBle);
    if (!output.empty()) ble_send(output);
#endif
  }

  void begin() {
    device.begin(now());
  }

#if OSC_WIFI
  static osc::ConnId id_of(Source source) {
#if OSC_BLE
    if (source == Source::Ble) return kBle;
#endif
    (void)source;
    return kTcp;
  }

  void handle(const HostMessage& message) {
    const std::string_view text(message.text, message.length);
    const osc::ConnId id = id_of(message.source);
    switch (message.kind) {
      case HostMessage::Kind::Opened:
        // A new TCP connection, or a Bluetooth LE host that subscribed:
        // it takes over only with HELLO.
        device.opened(id, message.source == Source::Tcp ? osc::Transport::Tcp : osc::Transport::Ble,
                      now());
        break;
      case HostMessage::Kind::Closed:
        device.closed(id, now());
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
    // The USB link is open while TinyUSB is ready.
    if (usb_connected() != usb_open) {
      usb_open = !usb_open;
      if (usb_open) {
        device.opened(kUsb, osc::Transport::Serial, now());
      } else {
        device.closed(kUsb, now());
      }
    }
    while (lines.next(line)) {
      device.receive(kUsb, line, now());
      flush();
    }
#if OSC_WIFI
    HostMessage message;
    while (take_host_message(message)) {
      handle(message);
      flush();
    }
#endif
    device.edges_lost(take_dropped_edges());
    device.poll(now());
    flush();
    // RESTART is the only request: no updater, no bootloader.
    if (device.take_request() == osc::Request::Restart && restart_at == 0) {
      restart_at = now() + kRestartAfter;
    }
    if (restart_at != 0 && now() >= restart_at) reboot();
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
