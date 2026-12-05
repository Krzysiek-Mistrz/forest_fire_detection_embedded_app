# Sensor drivers

Platform-independent sensor drivers shared by both nodes. Each driver has one common API and
an STM32 (HAL) and an ESP32-S3 (ESP-IDF) backend, selected at build time.

| Folder | Sensor | CMake target (STM32) | IDF component |
|---|---|---|---|
| [`temp_ds18b20/`](temp_ds18b20/README.md) | DS18B20 1-Wire temperature | `ds18b20` | `temp_ds18b20` |
| [`battery/`](battery/README.md) | Li-Ion pack voltage and state of charge | `batt_sense` | `battery` |

## Backend selection

| CMake option | Applies to |
|---|---|
| `-DSENSOR_TARGET=STM32\|ESP32` | All drivers |
| `-DDS18B20_TARGET=...` / `-DBATT_TARGET=...` | One driver; overrides `SENSOR_TARGET` |

If nothing is set, an ESP-IDF build selects ESP32 and anything else selects STM32.

## Adding the drivers to a node

**STM32** (`stm32_node/CMakeLists.txt`):

```cmake
add_subdirectory(../sensor_drivers/temp_ds18b20 ${CMAKE_BINARY_DIR}/temp_ds18b20)
add_subdirectory(../sensor_drivers/battery      ${CMAKE_BINARY_DIR}/battery)
target_link_libraries(${CMAKE_PROJECT_NAME} ds18b20 batt_sense)
```

**ESP32** (`esp32_node/CMakeLists.txt`, before `include($ENV{IDF_PATH}/...)`):

```cmake
list(APPEND EXTRA_COMPONENT_DIRS "${CMAKE_CURRENT_LIST_DIR}/../sensor_drivers")
```

ESP-IDF registers every subfolder as a component. Do not put a `CMakeLists.txt` directly in
`sensor_drivers/`, or ESP-IDF will treat the whole folder as a single component and stop
scanning it.

## Adding a new driver

Copy the layout of an existing driver folder:

- `<name>.h`: API, types, and an `#if` block that picks the backend from
  `<NAME>_PLATFORM_STM32` / `<NAME>_PLATFORM_ESP32`
- `<name>.c`: platform-independent logic
- `<name>_stm.c`, `<name>_esp.c`: the `<name>_port_*` backend functions
- `CMakeLists.txt`: an ESP-IDF component or an STM32 INTERFACE library, honouring
  `<NAME>_TARGET` and `SENSOR_TARGET`

Use Doxygen comments.
