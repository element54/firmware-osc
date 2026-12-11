// SPDX-License-Identifier: GPL-3.0-or-later
//
// OSC on the Arduino Due: the OSC core in the Arduino loop, fed by the pin
// interrupts (edges stamped there) and the native USB port.

#include <string>

#include "board.hpp"
#include "flash_storage.hpp"
#include "osc/device.hpp"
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

/// The one connection, over the native USB port.
constexpr osc::ConnId kUsb = 1;

/// micros() as 64 bits: it wraps after about 71 minutes, and the loop
/// looks far more often.
class Clock {
 public:
  osc::Micros now() {
    const uint32_t low = micros();
    if (low < last_) high_ += uint64_t{1} << 32;
    last_ = low;
    return high_ | low;
  }

  /// The 64-bit time of `stamp`, a micros() value taken shortly before.
  osc::Micros of(uint32_t stamp) {
    const osc::Micros current = now();
    return current - static_cast<uint32_t>(last_ - stamp);
  }

 private:
  uint32_t last_ = 0;
  uint64_t high_ = 0;
};

struct Core {
  PinHardware hardware;
  DueFlash flash;
  osc::PagedStorage storage{flash, {{"name", 1}, {"cfg", DueFlash::kPages - 1}}};
  osc::Device device;
  UsbLines lines;
  Clock clock;
  std::string line;
  /// Whether the core knows the USB link as open.
  bool usb_open = false;

  Core() : device(identity(), track_pins(), hardware, storage, features()) {}

  static osc::Features features() {
    osc::Features features;
    features.persist = true;
    return features;
  }

  void flush() {
    const std::string output = device.take_output(kUsb);
    if (!output.empty()) usb_send(output);
  }

  void begin() {
    device.begin(clock.now());
  }

  void step() {
    Edge edge;
    while (take_edge(edge)) {
      device.edge(edge.pin, edge.level != 0 ? osc::Level::High : osc::Level::Low,
                  clock.of(edge.at));
    }
    // The link is open while the host has the USB port configured.
    if (usb_configured() != usb_open) {
      usb_open = !usb_open;
      if (usb_open) {
        device.opened(kUsb, osc::Transport::Serial, clock.now());
      } else {
        device.closed(kUsb, clock.now());
      }
    }
    while (lines.next(line)) {
      device.receive(kUsb, line, clock.now());
      flush();
    }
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
