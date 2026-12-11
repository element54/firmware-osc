// SPDX-License-Identifier: GPL-3.0-or-later

#include "button.hpp"

#include "ble.hpp"
#include "board.hpp"
#include "driver/gpio.h"
#include "esp_log.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "osrp/button.hpp"
#include "wifi.hpp"

namespace osc {

namespace {

constexpr const char* kTag = "osc";

bool pressed() {
  return gpio_get_level(boot_button()) == 0;
}

osrp::Micros now() {
  return static_cast<osrp::Micros>(esp_timer_get_time());
}

void button_task(void*) {
  gpio_config_t config = {};
  config.pin_bit_mask = 1ULL << boot_button();
  config.mode = GPIO_MODE_INPUT;
  config.pull_up_en = GPIO_PULLUP_ENABLE;
  gpio_config(&config);
  vTaskDelay(pdMS_TO_TICKS(10));
  osrp::Button button(pressed());
  for (;;) {
    vTaskDelay(pdMS_TO_TICKS(50));
    switch (button.update(pressed(), now())) {
      case osrp::Button::Gesture::Short:
        ble_open_pairing();
        ESP_LOGW(kTag, "BOOT pressed: Bluetooth pairing open for 2 minutes");
        break;
      case osrp::Button::Gesture::Long:
        ESP_LOGW(kTag, "BOOT held: Wi-Fi settings and Bluetooth bonds forgotten");
        forget_wifi();
        ble_forget_bonds();
        vTaskDelay(pdMS_TO_TICKS(200));
        esp_restart();
        break;
      case osrp::Button::Gesture::None:
        break;
    }
  }
}

}  // namespace

void start_button() {
  xTaskCreate(button_task, "osc-button", 2560, nullptr, 2, nullptr);
}

}  // namespace osc
