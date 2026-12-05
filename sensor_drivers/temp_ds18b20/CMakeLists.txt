# DS18B20 temperature sensor driver.
#
# Backend is chosen with -DDS18B20_TARGET=STM32|ESP32.
# Left empty it falls back to SENSOR_TARGET (shared by all sensor drivers), then is
# detected: ESP-IDF build -> ESP32, anything else -> STM32.
#
# ESP-IDF : add this directory to EXTRA_COMPONENT_DIRS, it registers itself as a component.
# STM32   : add_subdirectory() it and link the `ds18b20` INTERFACE library to the firmware;
#           the sources are compiled with the firmware's own include paths (main.h, HAL).

if(NOT CMAKE_BUILD_EARLY_EXPANSION)  # ESP-IDF evaluates this file once in script mode
    set(DS18B20_TARGET "" CACHE STRING "DS18B20 backend: STM32 or ESP32 (empty = auto)")
    set_property(CACHE DS18B20_TARGET PROPERTY STRINGS "" STM32 ESP32)
    set(SENSOR_TARGET "" CACHE STRING "Backend for all sensor drivers: STM32 or ESP32 (empty = auto)")
endif()

if(NOT DS18B20_TARGET AND SENSOR_TARGET)
    string(TOUPPER "${SENSOR_TARGET}" _ds18b20_target)
elseif(NOT DS18B20_TARGET)
    if(ESP_PLATFORM OR COMMAND idf_component_register)
        set(_ds18b20_target ESP32)
    else()
        set(_ds18b20_target STM32)
    endif()
else()
    string(TOUPPER "${DS18B20_TARGET}" _ds18b20_target)
endif()

if(_ds18b20_target STREQUAL "ESP32")
    if(NOT COMMAND idf_component_register)
        message(FATAL_ERROR "DS18B20_TARGET=ESP32 needs an ESP-IDF build (add the dir to EXTRA_COMPONENT_DIRS)")
    endif()

    idf_component_register(
        SRCS "temp_ds18b20.c" "temp_ds18b20_esp.c"
        INCLUDE_DIRS "."
        REQUIRES esp_driver_gpio freertos
        PRIV_REQUIRES esp_rom)

    if(NOT CMAKE_BUILD_EARLY_EXPANSION)
        target_compile_definitions(${COMPONENT_LIB} PUBLIC DS18B20_PLATFORM_ESP32)
    endif()

elseif(_ds18b20_target STREQUAL "STM32")
    add_library(ds18b20 INTERFACE)
    target_sources(ds18b20 INTERFACE
        ${CMAKE_CURRENT_LIST_DIR}/temp_ds18b20.c
        ${CMAKE_CURRENT_LIST_DIR}/temp_ds18b20_stm.c)
    target_include_directories(ds18b20 INTERFACE ${CMAKE_CURRENT_LIST_DIR})
    target_compile_definitions(ds18b20 INTERFACE DS18B20_PLATFORM_STM32)

else()
    message(FATAL_ERROR "DS18B20_TARGET must be STM32 or ESP32, got '${DS18B20_TARGET}'")
endif()
