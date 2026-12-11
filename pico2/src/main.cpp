// SPDX-License-Identifier: GPL-3.0-or-later
//
// OSC on the Raspberry Pi Pico 2: the OSRP core in the Arduino loop, fed by
// the pin interrupts (edges stamped there) and the USB port.

#include <string>

#include "board.hpp"
#include "flash_storage.hpp"
#include "osrp/device.hpp"
#include "osrp/links.hpp"
#include "osrp/paged_storage.hpp"
#include "usb_link.hpp"

#include <Arduino.h>

namespace osc {

namespace {

/// Long enough for a flash write (the watchdog is fed before each erase);
/// the loop otherwise comes round within milliseconds.
constexpr uint32_t kWatchdogMs = 1000;

constexpr osrp::Links::Link kUsb = 1;

osrp::Micros now() {
  return time_us_64();
}

struct Core {
  PinHardware hardware;
  /// The first three sectors of the reserved area.
  PicoFlash flash{0, 3};
  osrp::PagedStorage storage{flash, {{"name", 1}, {"cfg", 2}}};
  osrp::Device device;
  /// One link only, but the same rules as boards with more.
  osrp::Links links{device};
  UsbLines lines;
  std::string line;

  Core() : device(identity(), track_pins(), hardware, &storage) {}

  void flush() {
    const std::string output = device.take_output();
    if (!output.empty() && links.active() == kUsb) usb_send(output);
  }

  void begin() {
    device.begin(now());
  }

  void step() {
    Edge edge;
    while (take_edge(edge)) {
      device.edge(edge.pin, edge.level != 0 ? osrp::Level::High : osrp::Level::Low, edge.at);
    }
    while (lines.next(line)) {
      links.receive(kUsb, line, now());
      flush();
    }
    if (!usb_connected()) links.closed(kUsb, now());
    device.edges_lost(take_dropped_edges());
    device.poll(now());
    flush();
  }
};

Core* core = nullptr;

}  // namespace

}  // namespace osc

void setup() {
  rp2040.wdt_begin(osc::kWatchdogMs);
  osc::start_usb();
  osc::core = new osc::Core();
  osc::core->begin();
}

void loop() {
  rp2040.wdt_reset();
  osc::core->step();
}
