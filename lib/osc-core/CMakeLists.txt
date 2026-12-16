# SPDX-License-Identifier: MIT
# The OSC core of the firmware: lines and the device's side of OSRP,
# without any hardware. Built as an ESP-IDF component on the device and as
# a plain library elsewhere: on the host for the tests (see host/) and in
# ports without ESP-IDF.
set(OSC_CORE_SOURCES src/line.cpp src/line_reader.cpp src/device.cpp src/device_io.cpp src/device_settings.cpp
                     src/settings.cpp src/text.cpp src/paged_storage.cpp src/ble.cpp src/name.cpp
                     src/device_update.cpp src/sha256.cpp src/radios.cpp src/image_mark.cpp src/setup_page.cpp
                     src/ethernet.cpp)

if(ESP_PLATFORM)
  idf_component_register(SRCS ${OSC_CORE_SOURCES} INCLUDE_DIRS include)
else()
  add_library(osc_core STATIC ${OSC_CORE_SOURCES})
  target_include_directories(osc_core PUBLIC include)
  target_compile_features(osc_core PUBLIC cxx_std_17)
endif()
