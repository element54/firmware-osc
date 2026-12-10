// SPDX-License-Identifier: GPL-3.0-or-later
//
// A TCA9554 I/O expander on I2C: eight ports, each an input (high
// impedance, as after power-up) or an output. OSC drives outputs only.

#pragma once

#include <cstdint>

#include "driver/gpio.h"
#include "driver/i2c_master.h"

namespace osc {

class Tca9554 {
 public:
  /// Opens the bus and leaves every port an input; false if it fails.
  bool begin(gpio_num_t sda, gpio_num_t scl, uint8_t address);
  /// Makes `port` (0–7) an output at `high`, the level first.
  void make_output(uint8_t port, bool high);
  /// Makes `port` an input again, which no longer drives anything.
  void release(uint8_t port);
  void write(uint8_t port, bool high);
  /// The level `port` is driven at.
  bool level(uint8_t port) const { return (output_ >> port) & 1; }

 private:
  void send(uint8_t reg, uint8_t value);

  i2c_master_dev_handle_t device_ = nullptr;
  uint8_t output_ = 0x00;
  /// The configuration register: a 1 is an input.
  uint8_t config_ = 0xFF;
};

}  // namespace osc
