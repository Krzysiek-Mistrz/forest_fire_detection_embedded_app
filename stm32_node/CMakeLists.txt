cmake_minimum_required(VERSION 3.22)

#
# This file is generated only once,
# and is not re-generated if converter is called multiple times.
#
# User is free to modify the file as much as necessary
#

# Setup compiler settings
set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS ON)


# Define the build type
if(NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE "Debug")
endif()

# Set the project name
set(CMAKE_PROJECT_NAME stm32_node)

# Enable compile command to ease indexing with e.g. clangd
set(CMAKE_EXPORT_COMPILE_COMMANDS TRUE)

# Core project settings
project(${CMAKE_PROJECT_NAME})
message("Build type: " ${CMAKE_BUILD_TYPE})

# Enable CMake support for ASM and C languages
enable_language(C ASM)

# Create an executable object type
add_executable(${CMAKE_PROJECT_NAME})

# Add STM32CubeMX generated sources
add_subdirectory(cmake/stm32cubemx)

# Link directories setup
target_link_directories(${CMAKE_PROJECT_NAME} PRIVATE
    # Add user defined library search paths
)

# Add sources to executable
target_sources(${CMAKE_PROJECT_NAME} PRIVATE
    # Add user sources here
    Core/Src/lora_app.c
    ../PortaLoRa/LoRa/LoRa.c
    ../PortaLoRa/LoRa/LoRa_waveshare.c
    ../PortaLoRa/LoRa/LoRa_port_stm32.c
    Core/Src/sensors_app.c
    # the PortaLoRa glue is an example of MeshLib, it is compiled straight from the submodule
    ../MeshLib/examples/portalora/src/portalora_glue.c
    # HAL ADC is not enabled in CubeMX (ADC1 is set up by hand in sensors_app.c), so its sources r added here
    Drivers/STM32L4xx_HAL_Driver/Src/stm32l4xx_hal_adc.c
    Drivers/STM32L4xx_HAL_Driver/Src/stm32l4xx_hal_adc_ex.c
)

# Add include paths
target_include_directories(${CMAKE_PROJECT_NAME} PRIVATE
    # Add user defined include paths
    ../PortaLoRa/LoRa
    ../common
    ../MeshLib/examples/portalora/include
)

# Add project symbols (macros)
target_compile_definitions(${CMAKE_PROJECT_NAME} PRIVATE
    # Add user defined symbols
    OWN_ID=0x0001 # unique mesh node ID, every node needs a different one
    HAL_ADC_MODULE_ENABLED # turns on HAL ADC w/o touching the generated stm32l4xx_hal_conf.h
)

# sensor libs, git submodules, DS18B20 over USART1 & battery over ADC1, the STM32 port is picked automatically
add_subdirectory(../DS18B20Lib ${CMAKE_BINARY_DIR}/DS18B20Lib)
add_subdirectory(../BatteryLib ${CMAKE_BINARY_DIR}/BatteryLib)

# mesh, git submodule, hardware agnostic core
add_subdirectory(../MeshLib ${CMAKE_BINARY_DIR}/MeshLib)

# Remove wrong libob.a library dependency when using cpp files
list(REMOVE_ITEM CMAKE_C_IMPLICIT_LINK_LIBRARIES ob)

# Add linked libraries
target_link_libraries(${CMAKE_PROJECT_NAME}
    stm32cubemx
    ds18b20
    batt_sense
    meshlib

    # Add user defined libraries
)
