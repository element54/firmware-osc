// SPDX-License-Identifier: GPL-3.0-or-later

#include "board.hpp"

#include <cstdio>

#include "ble.hpp"
#include "bootloader_random.h"
#include "driver/gpio.h"
#include "esp_app_desc.h"
#include "esp_mac.h"
#include "esp_random.h"
#include "esp_timer.h"
#include "expander.hpp"
#include "messages.hpp"
#include "osc/drop_counter.hpp"
#include "sdkconfig.h"
#include "wifi.hpp"

namespace osc {

namespace {

osc::DropCounter dropped_edges;

void edge_isr(void* arg) {
  const auto pin = static_cast<uint8_t>(reinterpret_cast<uintptr_t>(arg));
  const EdgeMessage edge{esp_timer_get_time(), pin,
                         static_cast<uint8_t>(gpio_get_level(static_cast<gpio_num_t>(pin)))};
  BaseType_t woken = pdFALSE;
  if (xQueueSendFromISR(channels.edges, &edge, &woken) != pdTRUE) dropped_edges.add();
  vTaskNotifyGiveFromISR(channels.core, &woken);
  portYIELD_FROM_ISR(woken);
}

#if CONFIG_OSC_BOARD_WAVESHARE_ETH_8DI_8RO
// Waveshare ESP32-S3-ETH-8DI-8RO, and its PoE version
// ESP32-S3-POE-ETH-8DI-8RO with the same pins. Its digital inputs DI1–DI8 are GPIO 4–11
// (with pull-up; an energised input reads low). Its relays are on a
// TCA9554 expander (I2C on GPIO 42 and 41, address 0x20), relay n on port
// n − 1, high = on; OSRP numbers them 49–56, past the chip's own GPIOs.
// Every other GPIO serves the board: Ethernet (12–16, 39), RS485 (17, 18),
// RGB LED (38), real-time clock (40–42), buzzer (46), SD card (45, 47, 48).
constexpr uint8_t kFirstInput = 4;
constexpr uint8_t kInputs = 8;
constexpr uint8_t kFirstRelay = 49;
constexpr uint8_t kRelays = 8;
constexpr gpio_num_t kExpanderSda = GPIO_NUM_42;
constexpr gpio_num_t kExpanderScl = GPIO_NUM_41;
constexpr uint8_t kExpanderAddress = 0x20;
constexpr gpio_num_t kBootButton = GPIO_NUM_0;
constexpr const char* kBoard = "waveshare-esp32-s3-eth-8di-8ro";
#elif CONFIG_IDF_TARGET_ESP32C3
// Left out: GPIO 0 (OSRP has no pin 0), 2 and 8 (strapping pins, often an
// LED on 8), 9 (the BOOT button), 11 (flash supply), 12–17 (flash), 18 and
// 19 (USB). 20 and 21 are the UART pins, free since there is no console.
constexpr uint8_t kTrackPins[] = {1, 3, 4, 5, 6, 7, 10, 20, 21};
constexpr gpio_num_t kBootButton = GPIO_NUM_9;
constexpr const char* kBoard = CONFIG_IDF_TARGET;
#elif CONFIG_IDF_TARGET_ESP32S3
// Left out: GPIO 0 (OSRP has no pin 0; also the BOOT button), 3, 45 and 46
// (strapping pins), 19 and 20 (USB), 26–32 (flash), 33–37 (octal flash or
// PSRAM on many modules), 38 and 48 (the RGB LED of DevKitC-1 boards), 43
// and 44 (UART0: the DevKitC-1's USB-UART bridge is wired to them, and the
// ROM prints on 43 while the chip starts).
constexpr uint8_t kTrackPins[] = {1,  2,  4,  5,  6,  7,  8,  9,  10, 11, 12,
                                  13, 14, 15, 16, 17, 18, 21, 39, 40, 41, 42, 47};
constexpr gpio_num_t kBootButton = GPIO_NUM_0;
constexpr const char* kBoard = CONFIG_IDF_TARGET;
#else
#error "OSC supports the ESP32-C3 and the ESP32-S3"
#endif

#if CONFIG_OSC_BOARD_WAVESHARE_ETH_8DI_8RO
Tca9554 expander;

bool on_expander(uint8_t pin) {
  return pin >= kFirstRelay && pin < kFirstRelay + kRelays;
}

uint8_t port_of(uint8_t pin) {
  return static_cast<uint8_t>(pin - kFirstRelay);
}
#endif

}  // namespace

std::vector<osc::PinInfo> track_pins() {
  std::vector<osc::PinInfo> pins;
#if CONFIG_OSC_BOARD_WAVESHARE_ETH_8DI_8RO
  for (uint8_t i = 0; i < kInputs; ++i) {
    pins.push_back({static_cast<uint8_t>(kFirstInput + i), "DI" + std::to_string(i + 1), true,
                    false, true, false});
  }
  for (uint8_t i = 0; i < kRelays; ++i) {
    pins.push_back({static_cast<uint8_t>(kFirstRelay + i), "RELAY" + std::to_string(i + 1),
                    false, true, false, false});
  }
#else
  for (uint8_t id : kTrackPins) {
    pins.push_back({id, "GPIO" + std::to_string(id), true, true, true, true});
  }
#endif
  return pins;
}

gpio_num_t boot_button() {
  return kBootButton;
}

osc::Identity identity() {
  uint8_t mac[6] = {};
  esp_efuse_mac_get_default(mac);
  char uid[13];
  std::snprintf(uid, sizeof uid, "%02X%02X%02X%02X%02X%02X", mac[0], mac[1], mac[2], mac[3],
                mac[4], mac[5]);
  return {esp_app_get_description()->version, kBoard, uid, esp_random()};
}

void release_outputs() {
#if CONFIG_OSC_BOARD_WAVESHARE_ETH_8DI_8RO
  for (uint8_t port = 0; port < kRelays; ++port) expander.release(port);
#endif
  // The chip's own GPIOs float from the reset on by themselves.
}

uint32_t take_dropped_edges() {
  return dropped_edges.take();
}

GpioHardware::GpioHardware() {
  gpio_install_isr_service(0);
#if CONFIG_OSC_BOARD_WAVESHARE_ETH_8DI_8RO
  expander.begin(kExpanderSda, kExpanderScl, kExpanderAddress);
#endif
}

void GpioHardware::make_input(uint8_t pin, osc::Pull pull) {
  const auto gpio = static_cast<gpio_num_t>(pin);
  gpio_config_t config = {};
  config.pin_bit_mask = 1ULL << pin;
  config.mode = GPIO_MODE_INPUT;
  config.pull_up_en = pull == osc::Pull::Up ? GPIO_PULLUP_ENABLE : GPIO_PULLUP_DISABLE;
  config.pull_down_en = pull == osc::Pull::Down ? GPIO_PULLDOWN_ENABLE : GPIO_PULLDOWN_DISABLE;
  config.intr_type = GPIO_INTR_ANYEDGE;
  gpio_config(&config);
  gpio_isr_handler_add(gpio, edge_isr, reinterpret_cast<void*>(static_cast<uintptr_t>(pin)));
}

void GpioHardware::make_output(uint8_t pin, osc::Level level) {
  const bool high = level == osc::Level::High;
#if CONFIG_OSC_BOARD_WAVESHARE_ETH_8DI_8RO
  if (on_expander(pin)) return expander.make_output(port_of(pin), high);
#endif
  const auto gpio = static_cast<gpio_num_t>(pin);
  // The level first, so the pin never shows the other one.
  gpio_set_level(gpio, high ? 1 : 0);
  gpio_config_t config = {};
  config.pin_bit_mask = 1ULL << pin;
  config.mode = GPIO_MODE_OUTPUT;
  config.intr_type = GPIO_INTR_DISABLE;
  gpio_config(&config);
}

void GpioHardware::release(uint8_t pin) {
#if CONFIG_OSC_BOARD_WAVESHARE_ETH_8DI_8RO
  if (on_expander(pin)) return expander.release(port_of(pin));
#endif
  const auto gpio = static_cast<gpio_num_t>(pin);
  gpio_isr_handler_remove(gpio);
  gpio_reset_pin(gpio);
}

void GpioHardware::write(uint8_t pin, osc::Level level) {
#if CONFIG_OSC_BOARD_WAVESHARE_ETH_8DI_8RO
  if (on_expander(pin)) return expander.write(port_of(pin), level == osc::Level::High);
#endif
  gpio_set_level(static_cast<gpio_num_t>(pin), level == osc::Level::High ? 1 : 0);
}

osc::Level GpioHardware::read(uint8_t pin) {
#if CONFIG_OSC_BOARD_WAVESHARE_ETH_8DI_8RO
  if (on_expander(pin)) {
    return expander.level(port_of(pin)) ? osc::Level::High : osc::Level::Low;
  }
#endif
  return gpio_get_level(static_cast<gpio_num_t>(pin)) != 0 ? osc::Level::High : osc::Level::Low;
}

void GpioHardware::random(uint8_t* bytes, std::size_t size) {
  // True random numbers need an entropy source: the RF subsystem while
  // Wi-Fi runs or the Bluetooth controller is enabled (it stays enabled
  // while Bluetooth LE is switched off, osc::RadioPlan), else the SAR ADC
  // for the moment (ESP-IDF, "Random Number Generation"). Only the core
  // task switches the radios, and it is the one here, so neither starts
  // meanwhile; no ADC is in use.
  if (wifi_running() || ble_running()) {
    esp_fill_random(bytes, size);
    return;
  }
  bootloader_random_enable();
  esp_fill_random(bytes, size);
  bootloader_random_disable();
}

}  // namespace osc
