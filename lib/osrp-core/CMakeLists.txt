# The OSRP core of the firmware: lines and the device's side of a session,
# without any hardware. Built as an ESP-IDF component on the device and as
# a plain library elsewhere: on the host for the tests (see host/) and in
# ports without ESP-IDF.
set(OSRP_SOURCES src/line.cpp src/line_reader.cpp src/device.cpp src/links.cpp src/paged_storage.cpp
                 src/ble.cpp src/name.cpp)

if(ESP_PLATFORM)
  idf_component_register(SRCS ${OSRP_SOURCES} INCLUDE_DIRS include)
else()
  add_library(osrp STATIC ${OSRP_SOURCES})
  target_include_directories(osrp PUBLIC include)
  target_compile_features(osrp PUBLIC cxx_std_17)
endif()
