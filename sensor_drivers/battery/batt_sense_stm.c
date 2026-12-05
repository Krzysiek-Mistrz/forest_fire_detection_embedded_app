/**
 * @file    batt_sense_stm.c
 * @brief   Battery sensing - STM32 HAL backend (any STM32 family).
 *
 * Uses only HAL_ADC_Start / HAL_ADC_PollForConversion / HAL_ADC_GetValue / HAL_ADC_Stop
 * and HAL_GPIO_WritePin, which exist with the same signatures on every STM32 family.
 *
 * @par Requirements
 *  - The ADC is configured in CubeMX with the battery channel as its only regular
 *    conversion (scan off, single conversion, software trigger). Run the family's ADC
 *    calibration (e.g. HAL_ADCEx_Calibration_Start on L4/G0/F3) once after MX_ADCx_Init().
 *  - The enable pin is a CubeMX GPIO_Output (push-pull).
 */

#include "batt_sense.h"

#if defined(BATT_PLATFORM_STM32)

#define BATT_STM32_DEFAULT_VREF_MV    3300U /**< Used when batt_adc_t::vref_mv is 0. */
#define BATT_STM32_DEFAULT_FULL_SCALE 4095U /**< Used when batt_adc_t::full_scale is 0 (12 bit). */
#define BATT_STM32_TIMEOUT_MS         10U   /**< Conversion poll timeout. */

batt_status_t batt_port_init(batt_t *batt)
{
    if (batt->adc.hadc == NULL) {
        return BATT_ERR_ARG;
    }
    if (batt->adc.vref_mv == 0) {
        batt->adc.vref_mv = BATT_STM32_DEFAULT_VREF_MV;
    }
    if (batt->adc.full_scale == 0) {
        batt->adc.full_scale = BATT_STM32_DEFAULT_FULL_SCALE;
    }
    return BATT_OK;
}

void batt_port_write_en(batt_t *batt, bool level)
{
    if (batt->en_pin.port != NULL) {
        HAL_GPIO_WritePin(batt->en_pin.port, batt->en_pin.pin, level ? GPIO_PIN_SET : GPIO_PIN_RESET);
    }
}

batt_status_t batt_port_read_mv(batt_t *batt, uint32_t *adc_mv)
{
    ADC_HandleTypeDef *hadc = batt->adc.hadc;

    if (HAL_ADC_Start(hadc) != HAL_OK) {
        return BATT_ERR_ADC;
    }
    if (HAL_ADC_PollForConversion(hadc, BATT_STM32_TIMEOUT_MS) != HAL_OK) {
        HAL_ADC_Stop(hadc);
        return BATT_ERR_ADC;
    }
    uint32_t raw = HAL_ADC_GetValue(hadc);
    HAL_ADC_Stop(hadc);

    *adc_mv = (uint32_t)(((uint64_t)raw * batt->adc.vref_mv + batt->adc.full_scale / 2U) /
                         batt->adc.full_scale);
    return BATT_OK;
}

uint32_t batt_port_max_input_mv(const batt_t *batt)
{
    return batt->adc.vref_mv;
}

/**
 * @brief  Default delay hook: HAL_Delay().
 * @note   Weak so a FreeRTOS project can override it with osDelay()/vTaskDelay().
 * @param  ms  Delay in ms.
 */
__weak void batt_stm32_delay_ms(uint32_t ms)
{
    HAL_Delay(ms);
}

void batt_port_delay_ms(uint32_t ms)
{
    batt_stm32_delay_ms(ms);
}

#endif /* BATT_PLATFORM_STM32 */
