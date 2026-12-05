# DS18B20 temperature driver

One API for the DS18B20 1-Wire sensor on both node types. The backend is picked at build
time, so application code stays the same on STM32 and ESP32.

| File | What it is |
|---|---|
| `temp_ds18b20.h` | Common API, types, 1-Wire commands, backend selection |
| `temp_ds18b20.c` | Shared protocol: ROM addressing, scratchpad, CRC, temperature math |
| `temp_ds18b20_stm.c` | STM32 backend (any family, HAL): 1-Wire on a **half-duplex U(S)ART** |
| `temp_ds18b20_esp.c` | ESP32-S3 backend (ESP-IDF): 1-Wire **bit-banged on an open-drain GPIO** |
| `CMakeLists.txt` | Builds the right pair of sources and defines the backend macro |

## Backend selection

The CMake option `DS18B20_TARGET` picks the backend:

| `DS18B20_TARGET` | Sources compiled | Macro defined |
|---|---|---|
| `STM32` | `temp_ds18b20.c` + `temp_ds18b20_stm.c` | `DS18B20_PLATFORM_STM32` |
| `ESP32` | `temp_ds18b20.c` + `temp_ds18b20_esp.c` | `DS18B20_PLATFORM_ESP32` |
| empty (default) | `SENSOR_TARGET` if set (shared by all drivers), else auto: ESP-IDF build → `ESP32`, anything else → `STM32` | |

If you add the files to a build by hand without CMake, define one of the macros yourself.
Without a macro, the header falls back to `ESP_PLATFORM` (ESP-IDF) or `USE_HAL_DRIVER` (CubeMX).

## Wiring (both targets)

```
3V3 ──┬───────────── DS18B20 VDD
      │
     4.7k
      │
MCU ──┴───────────── DS18B20 DQ
GND ──────────────── DS18B20 GND
```

The external 4.7 kΩ pull-up is required. Parasite power (VDD tied to GND) is not supported.

---

## STM32 (tested target: NUCLEO-L412KB)

### How it works

The U(S)ART runs in single-wire half-duplex mode and its TX pin is the DQ line. Bit timing
comes from the UART hardware, so interrupts and FreeRTOS cannot disturb it:

- reset/presence: 9600 baud, send `0xF0`. A changed echo means a sensor answered.
- write bit: 115200 baud, send `0x00` for 0 or `0xFF` for 1.
- read bit: 115200 baud, send `0xFF`. An echo of `0xFF` means 1, anything else means 0.

Any U(S)ART or LPUART instance on any STM32 family works. The driver only uses
`HAL_HalfDuplex_Init`, `HAL_UART_Transmit` and `HAL_UART_Receive`.

### 1. CubeMX setup

1. Pick a U(S)ART, set **Mode = Single Wire (Half-Duplex)**. The baud rate does not matter
   because the driver reprograms it.
2. In *GPIO Settings*, set the TX pin to **Alternate Function Open Drain**, no pull.
   Then check `HAL_UART_MspInit()` in `usart.c`: it must say `GPIO_MODE_AF_OD`.
3. Generate code.

> **NUCLEO-L412KB pin note:** `docs/pin_connection_stm32_node.md` puts DQ on **PA8**, but PA8
> has no U(S)ART TX function on the L412 (only `USART1_CK`). Use a TX-capable pin instead:
> **PA9 (D1) = USART1_TX** is free on this node. PB6 is the other USART1_TX option, but it is
> already used by a flame sensor. Move the DQ wire and the pull-up to PA9.

### 2. Add to the build (`stm32_node/CMakeLists.txt`)

Option A: link the CMake target. The sources compile with the firmware's own include paths,
so `main.h` and the HAL are found:

```cmake
set(DS18B20_TARGET STM32)   # optional, auto-detected anyway
add_subdirectory(../sensor_drivers/temp_ds18b20 ${CMAKE_BINARY_DIR}/temp_ds18b20)
target_link_libraries(${CMAKE_PROJECT_NAME} ds18b20)
```

Option B: add the files by hand, the same way PortaLoRa is added:

```cmake
target_sources(${CMAKE_PROJECT_NAME} PRIVATE
    ../sensor_drivers/temp_ds18b20/temp_ds18b20.c
    ../sensor_drivers/temp_ds18b20/temp_ds18b20_stm.c)
target_include_directories(${CMAKE_PROJECT_NAME} PRIVATE ../sensor_drivers/temp_ds18b20)
target_compile_definitions(${CMAKE_PROJECT_NAME} PRIVATE DS18B20_PLATFORM_STM32)
```

You can also pass the backend on the command line:
`cmake -S stm32_node -B build-stm -G Ninja -DDS18B20_TARGET=STM32 ...`

The header includes `main.h`, which pulls in the right `stm32xxxx_hal.h` for any family. A
project without `main.h` can set `-DDS18B20_STM32_HAL_INCLUDE="\"stm32f4xx_hal.h\""`.

### 3. Use it

```c
#include "temp_ds18b20.h"
#include "usart.h"                     /* huart1 from CubeMX */

static ds18b20_hw_t ds_hw = { .huart = &huart1 };
static ds18b20_t    ds;

void sensor_task(void *arg)
{
    while (ds18b20_init(&ds, &ds_hw) != DS18B20_OK) {
        osDelay(1000);                 /* no sensor / wiring problem, retry */
    }
    ds18b20_set_resolution(&ds, DS18B20_RES_10BIT);   /* 188 ms per conversion */

    for (;;) {
        float t;
        ds18b20_start_conversion(&ds);
        osDelay(ds18b20_conversion_time_ms(ds.resolution));   /* other tasks keep running */
        if (ds18b20_read_temp(&ds, &t) == DS18B20_OK) {
            /* use t */
        }
        osDelay(5000);
    }
}
```

The blocking helper `ds18b20_measure()` waits with `ds18b20_stm32_delay_ms()`, which is a
`__weak` wrapper around `HAL_Delay()`. In a FreeRTOS project, override it so the wait yields
the CPU:

```c
void ds18b20_stm32_delay_ms(uint32_t ms) { osDelay(ms); }
```

Notes:

- The driver calls `HAL_UART_DeInit`/`HAL_HalfDuplex_Init` whenever it switches between 9600
  and 115200 baud (once per reset). Do not share that UART with anything else.
- Each 1-Wire bit is one blocking UART byte, so a full temperature read takes about 10 ms.

---

## ESP32-S3 (ESP-IDF via PlatformIO)

### How it works

The DQ GPIO is open-drain input/output and the 1-Wire slots are bit-banged with
`esp_rom_delay_us()`, using the standard-speed timing from Maxim AN126. The timing-critical
part of each slot (at most about 70 µs) runs inside a spinlock critical section, so
interrupts and the scheduler cannot stretch it.

### 1. Add the component (`esp32_node/CMakeLists.txt`)

Next to the existing PortaLoRa line, before `include($ENV{IDF_PATH}/...)`:

```cmake
list(APPEND EXTRA_COMPONENT_DIRS "${CMAKE_CURRENT_LIST_DIR}/../sensor_drivers")
```

ESP-IDF scans `sensor_drivers/` and registers each driver folder as a component; this one
is `temp_ds18b20`, with the ESP32 backend. Nothing else is needed: `src/` is the main component, so it sees every component.
To force the backend, pass `-DDS18B20_TARGET=ESP32` (in PlatformIO:
`board_build.cmake_extra_args = -DDS18B20_TARGET=ESP32`).

The component needs `esp_driver_gpio`, `esp_rom` and `freertos`. These are IDF 5.x/6.x
component names.

### 2. Use it

DQ is on **GPIO16** per `docs/pin_connection_esp32_node.md`.

```c
#include "temp_ds18b20.h"
#include "esp_log.h"

static ds18b20_hw_t ds_hw = {
    .pin             = GPIO_NUM_16,
    .internal_pullup = true,   /* helps a little, the external 4.7k is still required */
};
static ds18b20_t ds;

void temp_task(void *arg)
{
    while (ds18b20_init(&ds, &ds_hw) != DS18B20_OK) {
        ESP_LOGW("ds18b20", "no sensor, retry");
        vTaskDelay(pdMS_TO_TICKS(1000));
    }

    for (;;) {
        float t;
        ds18b20_status_t st = ds18b20_measure(&ds, &t);   /* yields via vTaskDelay */
        if (st == DS18B20_OK) {
            ESP_LOGI("ds18b20", "%.2f C", t);
        } else {
            ESP_LOGW("ds18b20", "read error %d", st);
        }
        vTaskDelay(pdMS_TO_TICKS(5000));
    }
}
```

Notes:

- Use a GPIO that can drive an output. Avoid strapping pins (0, 3, 45, 46) and GPIO 35–37 on
  octal-PSRAM modules such as the N16R8 on this node.
- `ds18b20_port_delay_ms()` rounds up to whole FreeRTOS ticks. The project uses a 100 Hz
  tick, so a 94 ms wait becomes 100 ms instead of 90 ms.
- Do not share one bus between tasks without your own mutex.

---

## API summary

| Function | Purpose |
|---|---|
| `ds18b20_init(dev, hw)` | Open the bus, read the ROM of the **single** sensor, check CRC and family code, read the resolution |
| `ds18b20_init_rom(dev, hw, rom)` | Same, but for a known ROM code (several sensors on one bus) |
| `ds18b20_read_rom(hw, rom)` | READ_ROM, only valid with one device on the bus |
| `ds18b20_start_conversion(dev)` | Start a conversion and return immediately |
| `ds18b20_start_conversion_all(hw)` | SKIP_ROM + CONVERT_T: start every sensor on the bus at once |
| `ds18b20_conversion_time_ms(res)` | 94 / 188 / 375 / 750 ms for 9 / 10 / 11 / 12 bit |
| `ds18b20_read_temp(dev, &float)` | Last result in °C |
| `ds18b20_read_raw(dev, &int16)` | Last result in 1/16 °C, handy for LoRa payloads without floats |
| `ds18b20_measure(dev, &float)` | Start, wait, read (blocking) |
| `ds18b20_set_resolution(dev, res)` | Change the resolution, keep the TH/TL alarm bytes |
| `ds18b20_write_config(dev, th, tl, res)` | Write TH, TL and config, verified by reading them back |
| `ds18b20_save_config(dev)` | Copy the scratchpad to EEPROM so it survives a power cycle |
| `ds18b20_read_scratchpad(dev, buf9)` | Raw 9-byte scratchpad, CRC checked |
| `ds18b20_crc8(data, len)` | Dallas/Maxim CRC-8 |

Return codes (`ds18b20_status_t`):

| Code | Meaning |
|---|---|
| `DS18B20_OK` | Success |
| `DS18B20_ERR_NO_DEVICE` | No presence pulse, or the line is stuck low. Check the wiring and the pull-up |
| `DS18B20_ERR_CRC` | Corrupted read. All-zero data is also rejected, because it passes the CRC |
| `DS18B20_ERR_FAMILY` | The device on the bus is not a DS18B20 (family code is not `0x28`) |
| `DS18B20_ERR_BUS` | A UART/GPIO driver call failed, or a config write did not read back |
| `DS18B20_ERR_ARG` | NULL pointer or invalid parameter |

The sensor powers up reading **85.0 °C** until the first conversion finishes. Always start a
conversion before the first read.

## Changes from the original STM32 driver

- The ROM code `28 0D DE 58 D4 E1 3C 47` was hardcoded. It is now read with READ_ROM in
  `ds18b20_init()`, or passed to `ds18b20_init_rom()`.
- `huart1` and `Error_Handler()` were hardcoded. The UART is now passed in `ds18b20_hw_t`, and
  errors come back as status codes instead of stopping the MCU.
- The 1-Wire timing is unchanged: 9600-baud `0xF0` reset and 115200-baud `0x00`/`0xFF` bit
  slots. The UART frame format is now forced to 8N1, so a CubeMX setting cannot break it.
- New: resolution handling, undefined LSBs are cleared below 12 bit, CRC checks on the ROM,
  read-back of config writes, EEPROM save, and the conversion-time helper.
- The command macros now have a `DS18B20_CMD_` prefix, so `SKIP_ROM`, `MATCH_ROM` and the
  others no longer clash with other code.
