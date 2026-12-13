# SPDX-License-Identifier: GPL-3.0-or-later
#
# OSC firmware for the ESP32-C3 and ESP32-S3:
# `idf.py set-target esp32c3 build` or `idf.py set-target esp32s3 build`.
# The OSC core, shared with other ports, is the component osc-core in
# ../../../lib/osc-core (ESP-IDF names a component after its folder).
cmake_minimum_required(VERSION 3.22)

set(EXTRA_COMPONENT_DIRS "${CMAKE_CURRENT_LIST_DIR}/../../../lib/osc-core")

# The firmware version: the file VERSION at the repository's root.
set(OSC_VERSION_FILE "${CMAKE_CURRENT_LIST_DIR}/../../../VERSION")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${OSC_VERSION_FILE}")
file(READ "${OSC_VERSION_FILE}" PROJECT_VER)
string(STRIP "${PROJECT_VER}" PROJECT_VER)
include($ENV{IDF_PATH}/tools/cmake/project.cmake)
# One lock file per target (dependencies.lock.esp32c3, …), since the
# component manager writes the target into it: switching targets then
# changes no file that is checked in.
idf_build_set_property(DEPENDENCIES_LOCK dependencies.lock.${IDF_TARGET})
project(osc)
