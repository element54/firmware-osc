# SPDX-License-Identifier: GPL-3.0-or-later
idf_component_register(
  SRCS main.cpp board.cpp button.cpp expander.cpp storage.cpp usb_link.cpp tcp_link.cpp wifi.cpp
       ble.cpp ota.cpp
  INCLUDE_DIRS .
  REQUIRES osc-core esp_driver_gpio esp_driver_i2c esp_driver_usb_serial_jtag esp_timer esp_wifi
           esp_netif esp_event nvs_flash esp_http_server esp_app_format log bt bootloader_support
           app_update esp_partition)
# The firmware version in the image mark (board.cpp): the project's version,
# as in the app description.
idf_build_get_property(project_ver PROJECT_VER)
target_compile_definitions(${COMPONENT_LIB} PRIVATE OSC_VERSION="${project_ver}")
