// SPDX-License-Identifier: GPL-3.0-or-later

#include "expander.hpp"

#include "esp_log.h"

namespace osc {

namespace {

constexpr const char* kTag = "osc-expander";
constexpr uint8_t kOutputRegister = 0x01;
constexpr uint8_t kConfigRegister = 0x03;
constexpr int kTimeoutMs = 20;

}  // namespace

bool Tca9554::begin(gpio_num_t sda, gpio_num_t scl, uint8_t address) {
  i2c_master_bus_config_t bus_config = {};
  bus_config.i2c_port = I2C_NUM_0;
  bus_config.sda_io_num = sda;
  bus_config.scl_io_num = scl;
  bus_config.clk_source = I2C_CLK_SRC_DEFAULT;
  bus_config.glitch_ignore_cnt = 7;
  bus_config.flags.enable_internal_pullup = true;
  i2c_master_bus_handle_t bus = nullptr;
  if (i2c_new_master_bus(&bus_config, &bus) != ESP_OK) {
    ESP_LOGE(kTag, "no I2C bus");
    return false;
  }
  i2c_device_config_t device_config = {};
  device_config.dev_addr_length = I2C_ADDR_BIT_LEN_7;
  device_config.device_address = address;
  device_config.scl_speed_hz = 400'000;
  if (i2c_master_bus_add_device(bus, &device_config, &device_) != ESP_OK) {
    ESP_LOGE(kTag, "cannot add the expander");
    return false;
  }
  // Low levels ready, every port an input: nothing is switched on.
  send(kOutputRegister, output_);
  send(kConfigRegister, config_);
  return true;
}

void Tca9554::make_output(uint8_t port, bool high) {
  write(port, high);
  config_ &= static_cast<uint8_t>(~(1u << port));
  send(kConfigRegister, config_);
}

void Tca9554::release(uint8_t port) {
  config_ |= static_cast<uint8_t>(1u << port);
  send(kConfigRegister, config_);
  write(port, false);
}

void Tca9554::write(uint8_t port, bool high) {
  const uint8_t bit = static_cast<uint8_t>(1u << port);
  output_ = high ? (output_ | bit) : (output_ & static_cast<uint8_t>(~bit));
  send(kOutputRegister, output_);
}

void Tca9554::send(uint8_t reg, uint8_t value) {
  if (device_ == nullptr) return;
  const uint8_t bytes[2] = {reg, value};
  if (i2c_master_transmit(device_, bytes, sizeof bytes, kTimeoutMs) != ESP_OK) {
    ESP_LOGW(kTag, "writing register %u failed", reg);
  }
}

}  // namespace osc
