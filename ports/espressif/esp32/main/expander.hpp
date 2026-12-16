// SPDX-License-Identifier: MIT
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
  /// Sends again what a failed write could not; `true` once the expander
  /// holds what it should.
  bool retry();
  /// The level `port` is driven at.
  bool level(uint8_t port) const { return (output_ >> port) & 1; }

  /// Lets every port go (all low, then all inputs, as at power-up) by
  /// driving the bus pins itself, without the I2C driver, FreeRTOS or
  /// interrupts: for the panic handler, where neither may work. A slave
  /// holding SDA from a transfer the panic cut short is clocked free
  /// first. Each write is tried three times; a few milliseconds at most,
  /// never waiting on the bus. `true` if the expander took both writes.
  static bool release_all_polled(gpio_num_t sda, gpio_num_t scl, uint8_t address);

 private:
  /// Writes a register, tried three times; `false` if it failed.
  bool send(uint8_t reg, uint8_t value);
  /// Sends both registers unless the expander holds them already.
  void sync();
  void set(uint8_t port, bool high);

  i2c_master_dev_handle_t device_ = nullptr;
  uint8_t output_ = 0x00;
  /// The configuration register: a 1 is an input.
  uint8_t config_ = 0xFF;
  /// A write failed: the expander may not hold `output_` and `config_`.
  bool stale_ = false;
};

}  // namespace osc
