# SPDX-License-Identifier: GPL-3.0-or-later
idf_component_register(
  SRCS main.cpp board.cpp button.cpp expander.cpp storage.cpp usb_link.cpp tcp_link.cpp wifi.cpp
       ble.cpp ota.cpp
  INCLUDE_DIRS .
  REQUIRES osc-core esp_driver_gpio esp_driver_i2c esp_driver_usb_serial_jtag esp_timer esp_wifi
           esp_netif esp_event nvs_flash esp_http_server esp_app_format log bt bootloader_support
           app_update esp_partition)
# The board name in every image (ota.cpp), referenced or not.
target_link_libraries(${COMPONENT_LIB} INTERFACE "-u osc_image_board")
