// SPDX-License-Identifier: GPL-3.0-or-later
//
// The pins each supported chip offers OSRP (ESP32-C3, ESP32-S3) and what
// the device says about itself.

#pragma once

#include <vector>

#include "driver/gpio.h"
#include "osrp/device.hpp"

namespace osc {

/// The pins a track may use, numbered by GPIO; `board.cpp` says per chip
/// which and why the others are left out.
std::vector<osrp::PinInfo> track_pins();

/// The BOOT button, which held for 5 s forgets the Wi-Fi settings.
gpio_num_t boot_button();

/// Firmware version, board, uid (the factory MAC address in hex) and a
/// random boot number.
osrp::Identity identity();

/// Input edges dropped since the last call, because `channels.edges` was
/// full; only from the core task.
uint32_t take_dropped_edges();

/// Pins through the GPIO driver; input edges go to `channels.edges` with
/// their time, taken in the interrupt.
class GpioHardware : public osrp::Hardware {
 public:
  GpioHardware();
  void make_input(uint8_t pin, osrp::Pull pull) override;
  void make_output(uint8_t pin, osrp::Level level) override;
  void release(uint8_t pin) override;
  void write(uint8_t pin, osrp::Level level) override;
  osrp::Level read(uint8_t pin) override;
};

}  // namespace osc
