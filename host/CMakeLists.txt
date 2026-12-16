# SPDX-License-Identifier: MIT
# The firmware's OSC core (lib/osc-core), shared by every port, built on
# the host: its tests against the language-neutral test vectors in
# the osrp/ submodule, and a simulator that speaks OSRP over TCP for trying a
# host without a board.
#
#   cmake -S host -B build/osc-host
#   cmake --build build/osc-host
#   ctest --test-dir build/osc-host --output-on-failure
cmake_minimum_required(VERSION 3.16)
project(osc_host CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
  add_compile_options(-Wall -Wextra -Werror)
endif()

add_subdirectory(../lib/osc-core osc-core)

# Pins and storage without hardware, for the tests and the simulator.
add_library(osc_fakes INTERFACE)
target_include_directories(osc_fakes INTERFACE fakes)
target_link_libraries(osc_fakes INTERFACE osc_core)

enable_testing()
# The specification's test vectors; another folder may be given, e.g. a
# checkout of the specification with changes not yet in the submodule.
set(OSRP_VECTORS_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../osrp/test-vectors"
    CACHE PATH "The OSRP test vectors")

add_executable(osc_tests tests/main.cpp tests/line_test.cpp tests/line_reader_test.cpp tests/drop_counter_test.cpp
                          tests/paged_storage_test.cpp tests/ring_test.cpp
                          tests/outbox_test.cpp tests/button_test.cpp tests/ble_test.cpp tests/name_test.cpp
                          tests/session_test.cpp tests/sha256_test.cpp
                          tests/radios_test.cpp tests/device_test.cpp tests/keep_test.cpp
                          tests/image_mark_test.cpp tests/setup_page_test.cpp tests/ethernet_test.cpp
                          tests/sector_eraser_test.cpp tests/wide_clock_test.cpp tests/serial_link_test.cpp)
target_link_libraries(osc_tests PRIVATE osc_core osc_fakes)
# The core's own helpers (text.hpp), so the tests write hex as it does.
target_include_directories(osc_tests PRIVATE ../lib/osc-core/src)
target_compile_definitions(osc_tests PRIVATE OSRP_VECTORS="${OSRP_VECTORS_DIR}"
                                            OSRP_TEST_DATA="${CMAKE_CURRENT_SOURCE_DIR}/tests/data")
add_test(NAME osc_tests COMMAND osc_tests)

if(UNIX)
  # The firmware version (the file VERSION at the repository's root), which
  # the simulator sends with "-sim" appended.
  set(OSC_VERSION_FILE "${CMAKE_CURRENT_SOURCE_DIR}/../VERSION")
  set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${OSC_VERSION_FILE}")
  file(READ "${OSC_VERSION_FILE}" OSC_VERSION)
  string(STRIP "${OSC_VERSION}" OSC_VERSION)
  add_executable(osc_sim sim/main.cpp)
  target_link_libraries(osc_sim PRIVATE osc_core osc_fakes)
  target_compile_definitions(osc_sim PRIVATE OSC_VERSION="${OSC_VERSION}")
endif()
