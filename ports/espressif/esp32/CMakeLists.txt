# SPDX-License-Identifier: GPL-3.0-or-later
#
# OSC firmware for the ESP32-C3 and ESP32-S3:
# `idf.py set-target esp32c3 build` or `idf.py set-target esp32s3 build`.
# The OSRP core, shared with other ports, is the component osrp-core in
# ../../../lib/osrp-core (ESP-IDF names a component after its folder).
cmake_minimum_required(VERSION 3.22)

set(EXTRA_COMPONENT_DIRS "${CMAKE_CURRENT_LIST_DIR}/../../../lib/osrp-core")

set(PROJECT_VER "0.1.0")
include($ENV{IDF_PATH}/tools/cmake/project.cmake)
project(osc)
