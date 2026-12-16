// SPDX-License-Identifier: MIT

#include "expander.hpp"

#include "esp_log.h"
#include "esp_rom_sys.h"
#include "hal/gpio_ll.h"
#include "soc/gpio_sig_map.h"
#include "soc/gpio_struct.h"
#include "soc/io_mux_reg.h"

namespace osc {

namespace {

constexpr const char* kTag = "osc-expander";
constexpr uint8_t kOutputRegister = 0x01;
constexpr uint8_t kConfigRegister = 0x03;
constexpr int kTimeoutMs = 20;

/// I2C by hand at about 100 kHz on two open-drain pins taken from the I2C
/// peripheral: a level of 1 lets a line go and the pull-ups raise it. Only
/// register writes and the ROM's delay, so it works in the panic handler.
class PolledBus {
 public:
  PolledBus(gpio_num_t sda, gpio_num_t scl)
      : sda_(static_cast<uint32_t>(sda)), scl_(static_cast<uint32_t>(scl)) {
    take(sda_);
    take(scl_);
  }

  /// Up to nine clocks until a slave lets SDA go, then a stop.
  void recover() {
    for (int i = 0; i < 9 && !sda_high(); ++i) {
      set(scl_, false);
      wait();
      set(scl_, true);
      wait();
    }
    stop();
  }

  bool write_register(uint8_t address, uint8_t reg, uint8_t value) {
    start();
    const bool ok = send(static_cast<uint8_t>(address << 1)) && send(reg) && send(value);
    stop();
    return ok;
  }

 private:
  /// Both lines let go, then the pin's output moved from the I2C
  /// peripheral to the GPIO output register.
  static void take(uint32_t pin) {
    gpio_ll_set_level(&GPIO, pin, 1);
    gpio_ll_od_enable(&GPIO, pin);
    gpio_ll_pullup_en(&GPIO, pin);
    gpio_ll_input_enable(&GPIO, pin);
    gpio_ll_func_sel(&GPIO, static_cast<uint8_t>(pin), PIN_FUNC_GPIO);
    gpio_ll_set_output_signal_matrix_source(&GPIO, pin, SIG_GPIO_OUT_IDX, false);
    gpio_ll_set_output_enable_ctrl(&GPIO, static_cast<uint8_t>(pin), false, false);
    gpio_ll_output_enable(&GPIO, pin);
  }

  static void set(uint32_t pin, bool high) { gpio_ll_set_level(&GPIO, pin, high ? 1 : 0); }
  static void wait() { esp_rom_delay_us(5); }
  bool sda_high() const { return gpio_ll_get_level(&GPIO, sda_) != 0; }

  void start() {
    set(sda_, true);
    set(scl_, true);
    wait();
    set(sda_, false);
    wait();
    set(scl_, false);
    wait();
  }

  void stop() {
    set(sda_, false);
    wait();
    set(scl_, true);
    wait();
    set(sda_, true);
    wait();
  }

  /// One byte, most significant bit first; `true` if acknowledged. The
  /// TCA9554 does not stretch the clock, so nothing waits for SCL.
  bool send(uint8_t byte) {
    for (int bit = 7; bit >= 0; --bit) {
      set(sda_, ((byte >> bit) & 1) != 0);
      wait();
      set(scl_, true);
      wait();
      set(scl_, false);
    }
    set(sda_, true);
    wait();
    set(scl_, true);
    wait();
    const bool acknowledged = !sda_high();
    set(scl_, false);
    wait();
    return acknowledged;
  }

  uint32_t sda_;
  uint32_t scl_;
};

}  // namespace

bool Tca9554::release_all_polled(gpio_num_t sda, gpio_num_t scl, uint8_t address) {
  PolledBus bus(sda, scl);
  bus.recover();
  // The levels first, as in sync(): a port never shows the other level.
  bool low = false;
  for (int attempt = 0; attempt < 3 && !low; ++attempt) {
    low = bus.write_register(address, kOutputRegister, 0x00);
  }
  bool inputs = false;
  for (int attempt = 0; attempt < 3 && !inputs; ++attempt) {
    inputs = bus.write_register(address, kConfigRegister, 0xFF);
  }
  return low && inputs;
}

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
  stale_ = true;
  sync();
  return true;
}

void Tca9554::make_output(uint8_t port, bool high) {
  set(port, high);
  config_ &= static_cast<uint8_t>(~(1u << port));
  stale_ = true;
  sync();
}

void Tca9554::release(uint8_t port) {
  set(port, false);
  config_ |= static_cast<uint8_t>(1u << port);
  stale_ = true;
  sync();
}

void Tca9554::write(uint8_t port, bool high) {
  set(port, high);
  stale_ = true;
  sync();
}

void Tca9554::set(uint8_t port, bool high) {
  const uint8_t bit = static_cast<uint8_t>(1u << port);
  output_ = high ? (output_ | bit) : (output_ & static_cast<uint8_t>(~bit));
}

bool Tca9554::retry() {
  sync();
  return !stale_;
}

void Tca9554::sync() {
  if (!stale_ || device_ == nullptr) return;
  // The levels first, then which ports drive them, so that a port never
  // shows the other level.
  stale_ = !send(kOutputRegister, output_) || !send(kConfigRegister, config_);
}

bool Tca9554::send(uint8_t reg, uint8_t value) {
  if (device_ == nullptr) return true;
  const uint8_t bytes[2] = {reg, value};
  for (int attempt = 0; attempt < 3; ++attempt) {
    if (i2c_master_transmit(device_, bytes, sizeof bytes, kTimeoutMs) == ESP_OK) return true;
  }
  ESP_LOGW(kTag, "writing register %u failed", reg);
  return false;
}

}  // namespace osc
