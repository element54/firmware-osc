// SPDX-License-Identifier: GPL-3.0-or-later

#include "board.hpp"

#include <cstdio>

#include "driver/gpio.h"
#include "esp_app_desc.h"
#include "esp_mac.h"
#include "esp_random.h"
#include "esp_timer.h"
#include "messages.hpp"
#include "sdkconfig.h"

namespace osc {

namespace {

void edge_isr(void* arg) {
  const auto pin = static_cast<uint8_t>(reinterpret_cast<uintptr_t>(arg));
  const EdgeMessage edge{esp_timer_get_time(), pin,
                         static_cast<uint8_t>(gpio_get_level(static_cast<gpio_num_t>(pin)))};
  BaseType_t woken = pdFALSE;
  xQueueSendFromISR(channels.edges, &edge, &woken);
  vTaskNotifyGiveFromISR(channels.core, &woken);
  portYIELD_FROM_ISR(woken);
}

}  // namespace

#if CONFIG_IDF_TARGET_ESP32C3
// Left out: GPIO 0 (OSRP has no pin 0), 2 and 8 (strapping pins, often an
// LED on 8), 9 (the BOOT button), 11 (flash supply), 12–17 (flash), 18 and
// 19 (USB). 20 and 21 are the UART pins, free since there is no console.
constexpr uint8_t kTrackPins[] = {1, 3, 4, 5, 6, 7, 10, 20, 21};
constexpr gpio_num_t kBootButton = GPIO_NUM_9;
#elif CONFIG_IDF_TARGET_ESP32S3
// Left out: GPIO 0 (OSRP has no pin 0; also the BOOT button), 3, 45 and 46
// (strapping pins), 19 and 20 (USB), 26–32 (flash), 33–37 (octal flash or
// PSRAM on many modules), 38 and 48 (the RGB LED of DevKitC-1 boards), 43
// and 44 (UART0: the DevKitC-1's USB-UART bridge is wired to them, and the
// ROM prints on 43 while the chip starts).
constexpr uint8_t kTrackPins[] = {1,  2,  4,  5,  6,  7,  8,  9,  10, 11, 12,
                                  13, 14, 15, 16, 17, 18, 21, 39, 40, 41, 42, 47};
constexpr gpio_num_t kBootButton = GPIO_NUM_0;
#else
#error "OSC supports the ESP32-C3 and the ESP32-S3"
#endif

std::vector<osrp::PinInfo> track_pins() {
  std::vector<osrp::PinInfo> pins;
  for (uint8_t id : kTrackPins) {
    pins.push_back({id, "GPIO" + std::to_string(id), true, true, true, true});
  }
  return pins;
}

gpio_num_t boot_button() {
  return kBootButton;
}

osrp::Identity identity() {
  uint8_t mac[6] = {};
  esp_efuse_mac_get_default(mac);
  char uid[13];
  std::snprintf(uid, sizeof uid, "%02X%02X%02X%02X%02X%02X", mac[0], mac[1], mac[2], mac[3],
                mac[4], mac[5]);
  return {esp_app_get_description()->version, CONFIG_IDF_TARGET, uid, esp_random()};
}

GpioHardware::GpioHardware() {
  gpio_install_isr_service(0);
}

void GpioHardware::make_input(uint8_t pin, osrp::Pull pull) {
  const auto gpio = static_cast<gpio_num_t>(pin);
  gpio_config_t config = {};
  config.pin_bit_mask = 1ULL << pin;
  config.mode = GPIO_MODE_INPUT;
  config.pull_up_en = pull == osrp::Pull::Up ? GPIO_PULLUP_ENABLE : GPIO_PULLUP_DISABLE;
  config.pull_down_en = pull == osrp::Pull::Down ? GPIO_PULLDOWN_ENABLE : GPIO_PULLDOWN_DISABLE;
  config.intr_type = GPIO_INTR_ANYEDGE;
  gpio_config(&config);
  gpio_isr_handler_add(gpio, edge_isr, reinterpret_cast<void*>(static_cast<uintptr_t>(pin)));
}

void GpioHardware::make_output(uint8_t pin, osrp::Level level) {
  const auto gpio = static_cast<gpio_num_t>(pin);
  // The level first, so the pin never shows the other one.
  gpio_set_level(gpio, level == osrp::Level::High ? 1 : 0);
  gpio_config_t config = {};
  config.pin_bit_mask = 1ULL << pin;
  config.mode = GPIO_MODE_OUTPUT;
  config.intr_type = GPIO_INTR_DISABLE;
  gpio_config(&config);
}

void GpioHardware::release(uint8_t pin) {
  const auto gpio = static_cast<gpio_num_t>(pin);
  gpio_isr_handler_remove(gpio);
  gpio_reset_pin(gpio);
}

void GpioHardware::write(uint8_t pin, osrp::Level level) {
  gpio_set_level(static_cast<gpio_num_t>(pin), level == osrp::Level::High ? 1 : 0);
}

osrp::Level GpioHardware::read(uint8_t pin) {
  return gpio_get_level(static_cast<gpio_num_t>(pin)) != 0 ? osrp::Level::High : osrp::Level::Low;
}

}  // namespace osc
