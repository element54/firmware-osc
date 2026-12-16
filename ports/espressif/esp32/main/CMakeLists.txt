# SPDX-License-Identifier: MIT
set(sources main.cpp board.cpp button.cpp expander.cpp storage.cpp usb_link.cpp tcp_link.cpp
            wifi.cpp discovery.cpp ble.cpp ota.cpp)
# Only for a board with Ethernet; without it, nothing refers to the
# Ethernet driver and it is not in the image.
if(CONFIG_OSC_ETHERNET)
  list(APPEND sources ethernet.cpp)
endif()
idf_component_register(
  SRCS ${sources}
  INCLUDE_DIRS .
  REQUIRES osc-core esp_driver_gpio esp_driver_i2c esp_driver_usb_serial_jtag esp_timer esp_wifi
           esp_netif esp_event nvs_flash esp_http_server esp_app_format log bt bootloader_support
           app_update esp_partition esp_eth esp_driver_spi lwip)
# Every panic passes board.cpp first, which lets go of the outputs before
# ESP-IDF's handler restarts the chip.
target_link_options(${COMPONENT_LIB} INTERFACE "-Wl,--wrap=esp_panic_handler")
# The firmware version in the image mark (board.cpp): the project's version,
# as in the app description.
idf_build_get_property(project_ver PROJECT_VER)
target_compile_definitions(${COMPONENT_LIB} PRIVATE OSC_VERSION="${project_ver}")
