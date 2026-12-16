// SPDX-License-Identifier: MIT

#include "board.hpp"

#include <cstdio>

#include "driver/gpio.h"
#include "esp_attr.h"
#include "esp_mac.h"
#include "esp_random.h"
#include "esp_timer.h"
#include "expander.hpp"
#include "hal/gpio_ll.h"
#include "messages.hpp"
#include "osc/drop_counter.hpp"
#include "sdkconfig.h"

namespace osc {

namespace {

// The edge interrupt runs with the flash cache off too (the service is
// installed with ESP_INTR_FLAG_IRAM), so an edge during NVS or update
// writes is still taken in and stamped at once. All it reaches is in IRAM
// or internal RAM: esp_timer_get_time (CONFIG_ESP_TIMER_IN_IRAM), the
// FreeRTOS FromISR calls, the input register read inline, DropCounter::add
// with its atomics, which `flatten` inlines rather than calling a copy in
// flash, and the counter, the queue and the handles (no PSRAM).
#if !CONFIG_ESP_TIMER_IN_IRAM
#error "the edge interrupt needs esp_timer_get_time in IRAM"
#endif
#if CONFIG_FREERTOS_PLACE_ISR_FUNCTIONS_INTO_FLASH
#error "the edge interrupt needs the FreeRTOS FromISR functions in IRAM"
#endif

osc::DropCounter dropped_edges;

IRAM_ATTR __attribute__((flatten)) void edge_isr(void* arg) {
  const auto pin = static_cast<uint8_t>(reinterpret_cast<uintptr_t>(arg));
  const EdgeMessage edge{esp_timer_get_time(), pin,
                         static_cast<uint8_t>(gpio_ll_get_level(&GPIO, pin))};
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
#elif CONFIG_IDF_TARGET_ESP32C3
// Left out: GPIO 0 (OSRP has no pin 0), 2 and 8 (strapping pins, often an
// LED on 8), 9 (the BOOT button), 11 (flash supply), 12–17 (flash), 18 and
// 19 (USB). 20 and 21 are the UART pins, free since there is no console;
// 21 only as an input, since the ROM prints on it while the chip starts
// (an output there would switch during every start).
constexpr uint8_t kTrackPins[] = {1, 3, 4, 5, 6, 7, 10, 20, 21};
constexpr uint8_t kInputOnly = 21;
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
constexpr uint8_t kInputOnly = 0;  // none
#else
#error "OSC supports the ESP32-C3 and the ESP32-S3"
#endif

#if CONFIG_OSC_BOARD_WAVESHARE_ETH_8DI_8RO
Tca9554 expander;
/// Since when the expander has not taken what it should drive; 0 if it has.
osc::Micros stuck_since = 0;
/// How long a failed write is tried again before the device restarts.
constexpr osc::Micros kStuckFor = 1'000'000;
/// Set before that restart and kept through it (not through a power cut),
/// so that an expander that fails for good restarts the device once, not
/// over and over; cleared once the expander takes a write again.
RTC_NOINIT_ATTR uint32_t stuck_restart;
constexpr uint32_t kStuckRestart = 0x53545543;  // "STUC"

bool on_expander(uint8_t pin) {
  return pin >= kFirstRelay && pin < kFirstRelay + kRelays;
}

uint8_t port_of(uint8_t pin) {
  return static_cast<uint8_t>(pin - kFirstRelay);
}
#endif

/// Switches off the output driver of every track pin on the chip itself:
/// `esp_restart` and the panic handler reset the CPUs only, not the GPIO
/// peripheral, so a pin driven before would stay driven until the new
/// firmware configures it. Register writes only, so that the panic
/// handler can call it too. A pin made an output had its pulls switched
/// off (`make_output`), so it floats as after power-up.
void release_gpio_outputs() {
#if !CONFIG_OSC_BOARD_WAVESHARE_ETH_8DI_8RO
  for (uint8_t pin : kTrackPins) {
    gpio_ll_output_disable(&GPIO, pin);
    gpio_ll_set_output_enable_ctrl(&GPIO, pin, false, false);
  }
#endif
  // The Waveshare board drives no GPIO of its own: its relays are on the
  // expander.
}

}  // namespace

__attribute__((used)) const ImageMark kImageMark = image_mark(OSC_BOARD_NAME, OSC_VERSION);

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
    pins.push_back({id, "GPIO" + std::to_string(id), true, id != kInputOnly, true, true});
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
  return {image_mark_text(kImageMark.version), image_mark_text(kImageMark.board), uid,
          esp_random()};
}

void release_outputs() {
#if CONFIG_OSC_BOARD_WAVESHARE_ETH_8DI_8RO
  for (uint8_t port = 0; port < kRelays; ++port) expander.release(port);
#endif
  release_gpio_outputs();
}

bool outputs_stuck(osc::Micros now) {
#if CONFIG_OSC_BOARD_WAVESHARE_ETH_8DI_8RO
  if (expander.retry()) {
    stuck_since = 0;
    stuck_restart = 0;
    return false;
  }
  if (stuck_since == 0) stuck_since = now;
  if (now - stuck_since < kStuckFor || stuck_restart == kStuckRestart) return false;
  stuck_restart = kStuckRestart;
  return true;
#else
  (void)now;
  return false;
#endif
}

uint32_t take_dropped_edges() {
  return dropped_edges.take();
}

GpioHardware::GpioHardware() {
  gpio_install_isr_service(ESP_INTR_FLAG_IRAM);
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
  // An input without pull, as the pin is after a reset (gpio_reset_pin
  // would leave the pull-up on, which may switch what is wired to it).
  gpio_isr_handler_remove(static_cast<gpio_num_t>(pin));
  gpio_config_t config = {};
  config.pin_bit_mask = 1ULL << pin;
  config.mode = GPIO_MODE_INPUT;
  config.pull_up_en = GPIO_PULLUP_DISABLE;
  config.pull_down_en = GPIO_PULLDOWN_DISABLE;
  config.intr_type = GPIO_INTR_DISABLE;
  gpio_config(&config);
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

}  // namespace osc

// Every panic (the task watchdog, an abort, a crash) ends in ESP-IDF's
// esp_panic_handler, which restarts the chip without the core task and so
// without release_outputs. The linker sends it here first (`--wrap`,
// main/CMakeLists.txt), so the outputs go off before that restart too. It
// runs with the other core stalled, interrupts off and the flash cache on
// (ESP-IDF's own handler runs from flash): no driver, lock or FreeRTOS
// call, only register writes, each with a bounded time.
extern "C" void __real_esp_panic_handler(void* info);

extern "C" void __wrap_esp_panic_handler(void* info) {
  // Once: a panic while letting go goes straight on to the restart.
  static bool released = false;
  if (!released) {
    released = true;
    osc::release_gpio_outputs();
#if CONFIG_OSC_BOARD_WAVESHARE_ETH_8DI_8RO
    // Best effort: the expander may not answer (it may be why the core
    // task hung), and the restart follows either way.
    osc::Tca9554::release_all_polled(osc::kExpanderSda, osc::kExpanderScl,
                                     osc::kExpanderAddress);
#endif
  }
  __real_esp_panic_handler(info);
}
