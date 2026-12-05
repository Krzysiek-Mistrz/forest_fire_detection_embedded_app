/**
 * @file    temp_ds18b20.h
 * @brief   DS18B20 1-Wire temperature sensor driver - common API.
 *
 * One API, two backends picked at build time:
 *  - STM32 (any family, HAL): temp_ds18b20_stm.c, 1-Wire over a half-duplex U(S)ART.
 *  - ESP32-S3 (ESP-IDF): temp_ds18b20_esp.c, 1-Wire bit-banged on one open-drain GPIO.
 *
 * The protocol part (ROM/function commands, CRC, temperature math) lives in
 * temp_ds18b20.c and is shared by both.
 *
 * @par Backend selection
 * Define ::DS18B20_PLATFORM_STM32 or ::DS18B20_PLATFORM_ESP32
 * (sensor_drivers/temp_ds18b20/CMakeLists.txt does that from `-DDS18B20_TARGET=STM32|ESP32`).
 * Without an explicit define the header falls back to `ESP_PLATFORM` (ESP-IDF)
 * or `USE_HAL_DRIVER` (STM32CubeMX).
 */

#ifndef TEMP_DS18B20_H
#define TEMP_DS18B20_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* ---------------------------------------------------------------- backend select */
#if !defined(DS18B20_PLATFORM_STM32) && !defined(DS18B20_PLATFORM_ESP32)
#  if defined(ESP_PLATFORM)
/** @brief Selects the ESP32 (ESP-IDF) backend. */
#    define DS18B20_PLATFORM_ESP32
#  elif defined(USE_HAL_DRIVER)
/** @brief Selects the STM32 (HAL) backend. */
#    define DS18B20_PLATFORM_STM32
#  endif
#endif

#if defined(DS18B20_PLATFORM_STM32) && defined(DS18B20_PLATFORM_ESP32)
#  error "temp_ds18b20: define only one of DS18B20_PLATFORM_STM32 / DS18B20_PLATFORM_ESP32"
#endif

#if defined(DS18B20_PLATFORM_STM32)
/* CubeMX main.h pulls in the right stm32xxxx_hal.h for any family.
 * Projects without main.h can set DS18B20_STM32_HAL_INCLUDE, e.g. "stm32f4xx_hal.h". */
#  ifdef DS18B20_STM32_HAL_INCLUDE
#    include DS18B20_STM32_HAL_INCLUDE
#  else
#    include "main.h"
#  endif
#  ifndef HAL_UART_MODULE_ENABLED
#    error "temp_ds18b20: STM32 backend needs the HAL UART module (enable a U(S)ART in CubeMX)"
#  endif
#elif defined(DS18B20_PLATFORM_ESP32)
#  include "driver/gpio.h"
#  include "freertos/FreeRTOS.h"
#else
#  error "temp_ds18b20: no backend selected - define DS18B20_PLATFORM_STM32 or DS18B20_PLATFORM_ESP32"
#endif

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @defgroup ds18b20_cmd 1-Wire commands
 * @brief ROM and function commands of the DS18B20.
 * @{
 */
#define DS18B20_CMD_SEARCH_ROM        0xF0 /**< Enumerate ROM codes on the bus. */
#define DS18B20_CMD_READ_ROM          0x33 /**< Read ROM of the single device on the bus. */
#define DS18B20_CMD_MATCH_ROM         0x55 /**< Address one device by its ROM code. */
#define DS18B20_CMD_SKIP_ROM          0xCC /**< Address all devices on the bus. */
#define DS18B20_CMD_ALARM_SEARCH      0xEC /**< Enumerate devices with an alarm flag set. */

#define DS18B20_CMD_CONVERT_T         0x44 /**< Start a temperature conversion. */
#define DS18B20_CMD_READ_SCRATCHPAD   0xBE /**< Read the 9-byte scratchpad. */
#define DS18B20_CMD_WRITE_SCRATCHPAD  0x4E /**< Write TH, TL and config. */
#define DS18B20_CMD_COPY_SCRATCHPAD   0x48 /**< Copy TH, TL and config to EEPROM. */
#define DS18B20_CMD_RECALL_E2         0xB8 /**< Reload TH, TL and config from EEPROM. */
#define DS18B20_CMD_READ_POWER_SUPPLY 0xB4 /**< Check for parasite-powered devices. */
/** @} */

#define DS18B20_FAMILY_CODE           0x28 /**< First ROM byte of every DS18B20. */
#define DS18B20_ROM_SIZE              8    /**< ROM code length in bytes. */
#define DS18B20_SCRATCHPAD_SIZE       9    /**< Scratchpad length in bytes (incl. CRC). */

/** @brief Driver return codes. */
typedef enum {
    DS18B20_OK = 0,        /**< Success. */
    DS18B20_ERR_ARG,       /**< NULL pointer or bad parameter. */
    DS18B20_ERR_NO_DEVICE, /**< No presence pulse after reset - check wiring and pull-up. */
    DS18B20_ERR_CRC,       /**< CRC mismatch or all-zero data (line stuck low / glitch). */
    DS18B20_ERR_FAMILY,    /**< ROM is valid but the device is not a DS18B20. */
    DS18B20_ERR_BUS,       /**< Backend error (UART/GPIO driver call failed) or failed read-back. */
} ds18b20_status_t;

/** @brief Resolution, as the config register value (scratchpad byte 4). */
typedef enum {
    DS18B20_RES_9BIT  = 0x1F, /**< 0.5 degC, 94 ms conversion. */
    DS18B20_RES_10BIT = 0x3F, /**< 0.25 degC, 188 ms conversion. */
    DS18B20_RES_11BIT = 0x5F, /**< 0.125 degC, 375 ms conversion. */
    DS18B20_RES_12BIT = 0x7F, /**< 0.0625 degC, 750 ms conversion. */
} ds18b20_resolution_t;

#if defined(DS18B20_PLATFORM_STM32)
/** @brief STM32 bus description - fill the public fields, leave the private ones alone. */
typedef struct {
    UART_HandleTypeDef *huart; /**< U(S)ART whose TX pin is the DQ line, e.g. `&huart1`. */
    uint32_t baud;             /**< Private: currently programmed baud rate. */
} ds18b20_hw_t;
#elif defined(DS18B20_PLATFORM_ESP32)
/** @brief ESP32 bus description - fill the public fields, leave the private ones alone. */
typedef struct {
    gpio_num_t pin;            /**< DQ pin, e.g. `GPIO_NUM_16`. */
    bool internal_pullup;      /**< Also enable the ~45k internal pull-up (external 4.7k still needed). */
    portMUX_TYPE lock;         /**< Private: guards the timing-critical part of each slot. */
} ds18b20_hw_t;
#endif

/** @brief One sensor on the bus. */
typedef struct {
    ds18b20_hw_t *hw;                /**< Bus the sensor is on. */
    uint8_t rom[DS18B20_ROM_SIZE];   /**< 64-bit ROM code (family, serial, CRC). */
    bool match_rom;                  /**< true: address by ROM (MATCH_ROM), false: SKIP_ROM. */
    ds18b20_resolution_t resolution; /**< Current resolution, used for conversion timing. */
} ds18b20_t;

/**
 * @brief  Opens the bus and attaches to the single sensor on it.
 *
 * Resets the bus, runs READ_ROM (CRC and family code checked), stores the ROM for
 * MATCH_ROM addressing and reads the current resolution. READ_ROM only works with
 * exactly one device on the bus; for several sensors use ds18b20_init_rom().
 *
 * @param  dev  Sensor handle to fill.
 * @param  hw   Bus description; must stay valid while @p dev is used.
 * @return ::DS18B20_OK on success, otherwise an error code.
 */
ds18b20_status_t ds18b20_init(ds18b20_t *dev, ds18b20_hw_t *hw);

/**
 * @brief  Opens the bus and attaches to the sensor with the given ROM code (multi-drop bus).
 * @param  dev  Sensor handle to fill.
 * @param  hw   Bus description; must stay valid while @p dev is used.
 * @param  rom  8-byte ROM code of the sensor (CRC checked).
 * @return ::DS18B20_OK on success, ::DS18B20_ERR_ARG on a bad ROM, otherwise an error code.
 */
ds18b20_status_t ds18b20_init_rom(ds18b20_t *dev, ds18b20_hw_t *hw, const uint8_t rom[DS18B20_ROM_SIZE]);

/**
 * @brief  Reads the ROM code of the single device on the bus.
 * @param  hw   Opened bus.
 * @param  rom  Output buffer, 8 bytes.
 * @return ::DS18B20_OK on success, ::DS18B20_ERR_CRC on a corrupted read, otherwise an error code.
 */
ds18b20_status_t ds18b20_read_rom(ds18b20_hw_t *hw, uint8_t rom[DS18B20_ROM_SIZE]);

/**
 * @brief  Reads all 9 scratchpad bytes, CRC checked.
 * @param  dev         Sensor handle.
 * @param  scratchpad  Output buffer, 9 bytes.
 * @return ::DS18B20_OK on success, otherwise an error code.
 */
ds18b20_status_t ds18b20_read_scratchpad(ds18b20_t *dev, uint8_t scratchpad[DS18B20_SCRATCHPAD_SIZE]);

/**
 * @brief  Writes TH, TL and the config register to the scratchpad (RAM only), verified by read-back.
 * @note   Call ds18b20_save_config() to keep the values across power cycles.
 * @param  dev  Sensor handle.
 * @param  th   High alarm threshold in degC.
 * @param  tl   Low alarm threshold in degC.
 * @param  res  New resolution.
 * @return ::DS18B20_OK on success, ::DS18B20_ERR_BUS if the read-back differs, otherwise an error code.
 */
ds18b20_status_t ds18b20_write_config(ds18b20_t *dev, int8_t th, int8_t tl, ds18b20_resolution_t res);

/**
 * @brief  Changes only the resolution, keeps the current TH/TL alarm values.
 * @param  dev  Sensor handle.
 * @param  res  New resolution.
 * @return ::DS18B20_OK on success, otherwise an error code.
 */
ds18b20_status_t ds18b20_set_resolution(ds18b20_t *dev, ds18b20_resolution_t res);

/**
 * @brief  Stores TH/TL/config into the sensor EEPROM (COPY_SCRATCHPAD, blocks ~10 ms).
 * @param  dev  Sensor handle.
 * @return ::DS18B20_OK on success, otherwise an error code.
 */
ds18b20_status_t ds18b20_save_config(ds18b20_t *dev);

/**
 * @brief  Starts a temperature conversion and returns immediately.
 * @param  dev  Sensor handle.
 * @return ::DS18B20_OK on success, otherwise an error code.
 */
ds18b20_status_t ds18b20_start_conversion(ds18b20_t *dev);

/**
 * @brief  Starts a conversion on every sensor of the bus at once (SKIP_ROM + CONVERT_T).
 * @param  hw  Opened bus.
 * @return ::DS18B20_OK on success, otherwise an error code.
 */
ds18b20_status_t ds18b20_start_conversion_all(ds18b20_hw_t *hw);

/**
 * @brief  Worst-case conversion time for a resolution.
 * @param  res  Resolution.
 * @return Conversion time in ms (94/188/375/750).
 */
uint32_t ds18b20_conversion_time_ms(ds18b20_resolution_t res);

/**
 * @brief  Reads the last conversion result in raw units.
 * @param  dev  Sensor handle.
 * @param  raw  Output, temperature in 1/16 degC (undefined LSBs cleared below 12 bit).
 * @return ::DS18B20_OK on success, otherwise an error code.
 */
ds18b20_status_t ds18b20_read_raw(ds18b20_t *dev, int16_t *raw);

/**
 * @brief  Reads the last conversion result in degC.
 * @param  dev     Sensor handle.
 * @param  temp_c  Output, temperature in degC.
 * @return ::DS18B20_OK on success, otherwise an error code.
 */
ds18b20_status_t ds18b20_read_temp(ds18b20_t *dev, float *temp_c);

/**
 * @brief  Blocking helper: starts a conversion, waits the conversion time, reads degC.
 * @param  dev     Sensor handle.
 * @param  temp_c  Output, temperature in degC.
 * @return ::DS18B20_OK on success, otherwise an error code.
 */
ds18b20_status_t ds18b20_measure(ds18b20_t *dev, float *temp_c);

/**
 * @brief  Dallas/Maxim CRC-8 (polynomial x^8 + x^5 + x^4 + 1).
 * @param  data  Input bytes.
 * @param  size  Number of bytes.
 * @return CRC-8 of @p data.
 */
uint8_t ds18b20_crc8(const uint8_t *data, size_t size);

/**
 * @defgroup ds18b20_port Backend interface
 * @brief Implemented by temp_ds18b20_stm.c / temp_ds18b20_esp.c, used by temp_ds18b20.c.
 *        Not meant to be called by the application.
 * @{
 */

/**
 * @brief  Prepares the bus hardware (UART half-duplex / open-drain GPIO).
 * @param  hw  Bus description.
 * @return ::DS18B20_OK on success, otherwise an error code.
 */
ds18b20_status_t ds18b20_port_open(ds18b20_hw_t *hw);

/**
 * @brief  Sends a reset pulse and checks for a presence pulse.
 * @param  hw  Opened bus.
 * @return ::DS18B20_OK if a device answered, ::DS18B20_ERR_NO_DEVICE if not, otherwise an error code.
 */
ds18b20_status_t ds18b20_port_reset(ds18b20_hw_t *hw);

/**
 * @brief  Writes one bit slot.
 * @param  hw   Opened bus.
 * @param  bit  0 or 1.
 * @return ::DS18B20_OK on success, otherwise an error code.
 */
ds18b20_status_t ds18b20_port_write_bit(ds18b20_hw_t *hw, uint8_t bit);

/**
 * @brief  Reads one bit slot.
 * @param  hw   Opened bus.
 * @param  bit  Output, 0 or 1.
 * @return ::DS18B20_OK on success, otherwise an error code.
 */
ds18b20_status_t ds18b20_port_read_bit(ds18b20_hw_t *hw, uint8_t *bit);

/**
 * @brief  Millisecond delay used for conversion and EEPROM waits.
 * @param  ms  Delay in ms.
 */
void ds18b20_port_delay_ms(uint32_t ms);

/** @} */

#if defined(DS18B20_PLATFORM_STM32)
/**
 * @brief  STM32 delay hook used by ds18b20_port_delay_ms().
 * @note   Weak, defaults to HAL_Delay(); override with osDelay()/vTaskDelay() under an RTOS.
 * @param  ms  Delay in ms.
 */
void ds18b20_stm32_delay_ms(uint32_t ms);
#endif

#ifdef __cplusplus
}
#endif

#endif /* TEMP_DS18B20_H */
