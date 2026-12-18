cmake_minimum_required(VERSION 3.16.0)
# LoRa lib, ../PortaLoRa is an ESP-IDF component
list(APPEND EXTRA_COMPONENT_DIRS "${CMAKE_CURRENT_LIST_DIR}/../PortaLoRa")
# mesh, git submodule, an ESP-IDF component named like its folder
list(APPEND EXTRA_COMPONENT_DIRS "${CMAKE_CURRENT_LIST_DIR}/../MeshLib")
# sensor libs, git submodules, each one is an ESP-IDF component named like its folder
list(APPEND EXTRA_COMPONENT_DIRS "${CMAKE_CURRENT_LIST_DIR}/../DS18B20Lib")
list(APPEND EXTRA_COMPONENT_DIRS "${CMAKE_CURRENT_LIST_DIR}/../BatteryLib")
include($ENV{IDF_PATH}/tools/cmake/project.cmake)
project(esp32_node)
