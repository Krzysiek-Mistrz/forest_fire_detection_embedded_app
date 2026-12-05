/**
 * @file    batt_sense.h
 * @brief   Li-Ion battery voltage / state-of-charge sensing - common API.
 *
 * Hardware: a resistive divider (R1 top, R2 bottom) from the pack + to an ADC pin. A MOSFET
 * driven by an enable pin connects the divider only while measuring, so it does not
 * drain the cells the rest of the time.
 *
 * @verbatim
 *   PACK+ ──[MOSFET]──┬─ R1 ─┬─ R2 ─┬─ GND
 *              ▲             │
 *          enable pin     ADC pin
 * @endverbatim
 *
 * One API, two backends picked at build time:
 *  - STM32 (any family, HAL): batt_sense_stm.c, HAL ADC + GPIO.
 *  - ESP32-S3 (ESP-IDF): batt_sense_esp.c, adc_oneshot + curve-fitting calibration.
 *
 * The divider math, averaging and the Li-Ion SoC curve live in batt_sense.c.
 *
 * @par Backend selection
 * Define ::BATT_PLATFORM_STM32 or ::BATT_PLATFORM_ESP32
 * (sensor_drivers/battery/CMakeLists.txt does that from `-DBATT_TARGET=STM32|ESP32`
 * or the shared `-DSENSOR_TARGET`). Without an explicit define the header falls back to
 * `ESP_PLATFORM` (ESP-IDF) or `USE_HAL_DRIVER` (STM32CubeMX).
 */

#ifndef BATT_SENSE_H
#define BATT_SENSE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* ---------------------------------------------------------------- backend select */
#if !defined(BATT_PLATFORM_STM32) && !defined(BATT_PLATFORM_ESP32)
#  if defined(ESP_PLATFORM)
/** @brief Selects the ESP32 (ESP-IDF) backend. */
#    define BATT_PLATFORM_ESP32
#  elif defined(USE_HAL_DRIVER)
/** @brief Selects the STM32 (HAL) backend. */
#    define BATT_PLATFORM_STM32
#  endif
#endif

#if defined(BATT_PLATFORM_STM32) && defined(BATT_PLATFORM_ESP32)
#  error "batt_sense: define only one of BATT_PLATFORM_STM32 / BATT_PLATFORM_ESP32"
#endif

#if defined(BATT_PLATFORM_STM32)
/* CubeMX main.h pulls in the right stm32xxxx_hal.h for any family.
 * Projects without main.h can set BATT_STM32_HAL_INCLUDE, e.g. "stm32f4xx_hal.h". */
#  ifdef BATT_STM32_HAL_INCLUDE
#    include BATT_STM32_HAL_INCLUDE
#  else
#    include "main.h"
#  endif
#  ifndef HAL_ADC_MODULE_ENABLED
#    error "batt_sense: STM32 backend needs the HAL ADC module (enable an ADC in CubeMX)"
#  endif
#elif defined(BATT_PLATFORM_ESP32)
#  include "driver/gpio.h"
#  include "esp_adc/adc_cali.h"
#  include "esp_adc/adc_oneshot.h"
#else
#  error "batt_sense: no backend selected - define BATT_PLATFORM_STM32 or BATT_PLATFORM_ESP32"
#endif

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @defgroup batt_cfg Build-time tuning
 * @brief Override with -D on the compiler command line.
 * @{
 */
#ifndef BATT_SETTLE_MS
#  define BATT_SETTLE_MS     10U  /**< Wait after switching the divider on, before sampling. */
#endif
#ifndef BATT_ADC_SAMPLES
#  define BATT_ADC_SAMPLES   8U   /**< ADC samples averaged per measurement. */
#endif
/** @} */

/**
 * @defgroup batt_liion Standard Li-Ion cell parameters
 * @{
 */
#define BATT_CELL_FULL_MV    4200U /**< Fully charged cell, open-circuit. */
#define BATT_CELL_NOMINAL_MV 3700U /**< Nominal cell voltage. */
#define BATT_CELL_EMPTY_MV   3000U /**< Discharge cut-off, counted as 0 %. */
/** @} */

/**
 * @defgroup batt_soc State-of-charge fixed-point format
 * @brief SoC is an unsigned Q8.8 number of percent: value / 256 = percent.
 *        0 % = 0x0000, 50 % = 0x3200, 100 % = 0x6400 (25600).
 * @{
 */
#define BATT_SOC_FRAC_BITS   8U                                   /**< Fractional bits. */
#define BATT_SOC_ONE_PCT     (1U << BATT_SOC_FRAC_BITS)           /**< 1 % in Q8.8. */
#define BATT_SOC_FULL        (100U * BATT_SOC_ONE_PCT)            /**< 100 % in Q8.8. */
#define BATT_SOC_TO_PCT(q)   ((q) >> BATT_SOC_FRAC_BITS)          /**< Whole percent (floor). */
#define BATT_SOC_TO_FLOAT(q) ((float)(q) / (float)BATT_SOC_ONE_PCT) /**< Percent as float. */
/** @} */

/** @brief Driver return codes. */
typedef enum {
    BATT_OK = 0,     /**< Success. */
    BATT_ERR_ARG,    /**< NULL pointer or bad configuration (R1/R2/S, divider output too high). */
    BATT_ERR_ADC,    /**< ADC driver call failed. */
    BATT_ERR_GPIO,   /**< Enable pin configuration failed. */
} batt_status_t;

/** @brief Level that turns the divider MOSFET on. */
typedef enum {
    BATT_EN_ACTIVE_LOW  = 0, /**< Pin low = divider connected (e.g. P-MOSFET high side). */
    BATT_EN_ACTIVE_HIGH = 1, /**< Pin high = divider connected (e.g. N-MOSFET low side). */
} batt_en_polarity_t;

#if defined(BATT_PLATFORM_STM32)
/** @brief STM32 enable pin. Set @c port to NULL when there is no MOSFET. */
typedef struct {
    GPIO_TypeDef *port; /**< GPIO port, e.g. `GPIOA`; must be a CubeMX GPIO_Output. */
    uint16_t      pin;  /**< GPIO pin mask, e.g. `GPIO_PIN_1`. */
} batt_pin_t;

/** @brief STM32 ADC input - fill the public fields. */
typedef struct {
    ADC_HandleTypeDef *hadc;  /**< ADC with the battery channel as its only regular conversion. */
    uint32_t vref_mv;         /**< ADC reference (VDDA/VREF+) in mV; 0 = 3300. */
    uint32_t full_scale;      /**< Max raw value (4095 for 12 bit); 0 = 4095. */
} batt_adc_t;
#elif defined(BATT_PLATFORM_ESP32)
/** @brief ESP32 enable pin. Set to `GPIO_NUM_NC` when there is no MOSFET. */
typedef gpio_num_t batt_pin_t;

/** @brief ESP32 ADC input - fill the public fields, leave the private ones alone. */
typedef struct {
    gpio_num_t pin;                      /**< ADC-capable GPIO (use ADC1: GPIO1..10 on the S3). */
    adc_oneshot_unit_handle_t unit;      /**< Optional: an existing oneshot unit to share; NULL = create. */
    adc_channel_t channel;               /**< Private: channel resolved from @c pin. */
    adc_cali_handle_t cali;              /**< Private: calibration handle, NULL if unavailable. */
} batt_adc_t;
#endif

/** @brief Battery sensing module description. */
typedef struct {
    uint32_t r1_ohm;                /**< Divider top resistor (pack side), ohm. */
    uint32_t r2_ohm;                /**< Divider bottom resistor (GND side), ohm. */
    uint8_t  s_rating;              /**< Number of Li-Ion cells in series (1S, 2S, ...). */
    batt_pin_t en_pin;              /**< Pin driving the divider MOSFET. */
    batt_en_polarity_t en_polarity; /**< Active level of @c en_pin. */
    batt_adc_t adc;                 /**< Platform ADC input. */
} batt_t;

/**
 * @brief  Validates the configuration, prepares the ADC and switches the divider off.
 *
 * Fails with ::BATT_ERR_ARG if R1/R2/S are zero or a full pack (S x 4.2 V) would put
 * more than the ADC input range on the ADC pin.
 *
 * @param  batt  Module description; must stay valid while used.
 * @return ::BATT_OK on success, otherwise an error code.
 */
batt_status_t batt_init(batt_t *batt);

/**
 * @brief  Measures the pack voltage (all cells in series).
 *
 * Switches the divider on, waits ::BATT_SETTLE_MS, averages ::BATT_ADC_SAMPLES samples,
 * switches it off and scales by (R1 + R2) / R2.
 *
 * @param  batt     Initialised module.
 * @param  pack_mv  Output, pack voltage in mV.
 * @return ::BATT_OK on success, otherwise an error code.
 */
batt_status_t batt_read_voltage_mv(batt_t *batt, uint32_t *pack_mv);

/**
 * @brief  Estimates the state of charge from the measured voltage.
 * @param  batt  Initialised module.
 * @param  soc   Output, 0..100 % in Q8.8 (see @ref batt_soc).
 * @return ::BATT_OK on success, otherwise an error code.
 */
batt_status_t batt_read_soc(batt_t *batt, uint16_t *soc);

/**
 * @brief  One measurement, both results.
 * @param  batt     Initialised module.
 * @param  pack_mv  Output, pack voltage in mV (may be NULL).
 * @param  soc      Output, 0..100 % in Q8.8 (may be NULL).
 * @return ::BATT_OK on success, otherwise an error code.
 */
batt_status_t batt_read(batt_t *batt, uint32_t *pack_mv, uint16_t *soc);

/**
 * @brief  Converts one cell's open-circuit voltage to state of charge.
 *
 * Piecewise-linear interpolation over a typical Li-Ion OCV curve (4.20 V = 100 %,
 * 3.00 V = 0 %). Accurate only with the cell at rest or under light load.
 *
 * @param  cell_mv  Cell voltage in mV.
 * @return 0..100 % in Q8.8, clamped.
 */
uint16_t batt_soc_from_cell_mv(uint32_t cell_mv);

/**
 * @defgroup batt_port Backend interface
 * @brief Implemented by batt_sense_stm.c / batt_sense_esp.c, used by batt_sense.c.
 *        Not meant to be called by the application.
 * @{
 */

/**
 * @brief  Prepares the ADC input and the enable pin.
 * @param  batt  Module description.
 * @return ::BATT_OK on success, otherwise an error code.
 */
batt_status_t batt_port_init(batt_t *batt);

/**
 * @brief  Drives the enable pin to a level (no-op without an enable pin).
 * @param  batt   Module description.
 * @param  level  true = high, false = low.
 */
void batt_port_write_en(batt_t *batt, bool level);

/**
 * @brief  Takes one ADC sample.
 * @param  batt    Module description.
 * @param  adc_mv  Output, voltage at the ADC pin in mV.
 * @return ::BATT_OK on success, otherwise an error code.
 */
batt_status_t batt_port_read_mv(batt_t *batt, uint32_t *adc_mv);

/**
 * @brief  Highest voltage the ADC input can measure.
 * @param  batt  Module description.
 * @return Input range in mV.
 */
uint32_t batt_port_max_input_mv(const batt_t *batt);

/**
 * @brief  Millisecond delay used for the divider settle time.
 * @param  ms  Delay in ms.
 */
void batt_port_delay_ms(uint32_t ms);

/** @} */

#if defined(BATT_PLATFORM_STM32)
/**
 * @brief  STM32 delay hook used by batt_port_delay_ms().
 * @note   Weak, defaults to HAL_Delay(); override with osDelay()/vTaskDelay() under an RTOS.
 * @param  ms  Delay in ms.
 */
void batt_stm32_delay_ms(uint32_t ms);
#endif

#ifdef __cplusplus
}
#endif

#endif /* BATT_SENSE_H */
