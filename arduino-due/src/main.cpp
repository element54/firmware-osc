// SPDX-License-Identifier: GPL-3.0-or-later
//
// OSC on the Arduino Due: the OSRP core in the Arduino loop, fed by the pin
// interrupts (edges stamped there) and the native USB port.

#include <string>

#include "board.hpp"
#include "flash_storage.hpp"
#include "osrp/device.hpp"
#include "osrp/links.hpp"
#include "usb_link.hpp"

// Last: it defines min and max as macros, which the standard headers trip
// over.
#include <Arduino.h>
#undef min
#undef max

namespace osc {

namespace {

/// Long enough for a flash write; the loop otherwise comes round within
/// milliseconds.
constexpr uint32_t kWatchdogMs = 1000;

constexpr osrp::Links::Link kUsb = 1;

/// micros() as 64 bits: it wraps after about 71 minutes, and the loop
/// looks far more often.
class Clock {
 public:
  osrp::Micros now() {
    const uint32_t low = micros();
    if (low < last_) high_ += uint64_t{1} << 32;
    last_ = low;
    return high_ | low;
  }

  /// The 64-bit time of `stamp`, a micros() value taken shortly before.
  osrp::Micros of(uint32_t stamp) {
    const osrp::Micros current = now();
    return current - static_cast<uint32_t>(last_ - stamp);
  }

 private:
  uint32_t last_ = 0;
  uint64_t high_ = 0;
};

struct Core {
  PinHardware hardware;
  DueFlash flash;
  osrp::PagedStorage storage{flash, {{"name", 1}, {"cfg", DueFlash::kPages - 1}}};
  osrp::Device device;
  /// One link only, but the same rules as boards with more.
  osrp::Links links{device};
  UsbLines lines;
  Clock clock;
  std::string line;

  Core() : device(identity(), track_pins(), hardware, &storage) {}

  void flush() {
    const std::string output = device.take_output();
    if (!output.empty() && links.active() == kUsb) usb_send(output);
  }

  void begin() {
    device.begin(clock.now());
  }

  void step() {
    Edge edge;
    while (take_edge(edge)) {
      device.edge(edge.pin, edge.level != 0 ? osrp::Level::High : osrp::Level::Low,
                  clock.of(edge.at));
    }
    while (lines.next(line)) {
      links.receive(kUsb, line, clock.now());
      flush();
    }
    if (!usb_configured()) links.closed(kUsb, clock.now());
    device.edges_lost(take_dropped_edges());
    device.poll(clock.now());
    flush();
  }
};

Core* core = nullptr;

}  // namespace

}  // namespace osc

// Called by the Arduino core before setup(); without it the watchdog is off.
void watchdogSetup() {
  watchdogEnable(osc::kWatchdogMs);
}

void setup() {
  SerialUSB.begin(115200);
  osc::core = new osc::Core();
  osc::core->begin();
}

void loop() {
  watchdogReset();
  osc::core->step();
}
