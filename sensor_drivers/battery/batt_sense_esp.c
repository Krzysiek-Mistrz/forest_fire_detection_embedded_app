/**
 * @file    batt_sense_esp.c
 * @brief   Battery sensing - ESP32-S3 backend (ESP-IDF).
 *
 * ADC via the adc_oneshot driver at 12 dB attenuation (about 0..3.1 V input), converted to
 * mV with the chip's curve-fitting calibration (eFuse data). Without calibration data the
 * raw value is scaled linearly, which is less accurate.
 *
 * @par Requirements
 *  - The ADC pin is on ADC1 (GPIO1..10 on the S3); ADC2 is shared with Wi-Fi.
 *  - If other code already uses the same ADC unit in oneshot mode, pass its handle in
 *    batt_adc_t::unit - a unit can only be created once.
 */

#include "batt_sense.h"

#if defined(BATT_PLATFORM_ESP32)

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#define BATT_ESP_ATTEN        ADC_ATTEN_DB_12 /**< Attenuation for the battery channel. */
#define BATT_ESP_MAX_INPUT_MV 3100U           /**< Usable input range at 12 dB. */
#define BATT_ESP_RAW_MAX      4095U           /**< 12-bit full scale, for the uncalibrated fallback. */

batt_status_t batt_port_init(batt_t *batt)
{
    batt_adc_t *adc = &batt->adc;

    if (batt->en_pin != GPIO_NUM_NC) {
        if (!GPIO_IS_VALID_OUTPUT_GPIO(batt->en_pin)) {
            return BATT_ERR_ARG;
        }
        gpio_config_t en_cfg = {
            .pin_bit_mask = 1ULL << batt->en_pin,
            .mode         = GPIO_MODE_OUTPUT,
            .pull_up_en   = GPIO_PULLUP_DISABLE,
            .pull_down_en = GPIO_PULLDOWN_DISABLE,
            .intr_type    = GPIO_INTR_DISABLE,
        };
        /* Latch the inactive level first so the divider never blips on. */
        gpio_set_level(batt->en_pin, batt->en_polarity == BATT_EN_ACTIVE_HIGH ? 0 : 1);
        if (gpio_config(&en_cfg) != ESP_OK) {
            return BATT_ERR_GPIO;
        }
    }

    adc_unit_t unit_id;
    if (adc_oneshot_io_to_channel(adc->pin, &unit_id, &adc->channel) != ESP_OK) {
        return BATT_ERR_ARG; /* not an ADC pin */
    }

    if (adc->unit == NULL) {
        adc_oneshot_unit_init_cfg_t unit_cfg = {
            .unit_id  = unit_id,
            .ulp_mode = ADC_ULP_MODE_DISABLE,
        };
        if (adc_oneshot_new_unit(&unit_cfg, &adc->unit) != ESP_OK) {
            return BATT_ERR_ADC;
        }
    }

    adc_oneshot_chan_cfg_t chan_cfg = {
        .atten    = BATT_ESP_ATTEN,
        .bitwidth = ADC_BITWIDTH_DEFAULT,
    };
    if (adc_oneshot_config_channel(adc->unit, adc->channel, &chan_cfg) != ESP_OK) {
        return BATT_ERR_ADC;
    }

    adc->cali = NULL;
#if ADC_CALI_SCHEME_CURVE_FITTING_SUPPORTED
    adc_cali_curve_fitting_config_t cali_cfg = {
        .unit_id  = unit_id,
        .chan     = adc->channel,
        .atten    = BATT_ESP_ATTEN,
        .bitwidth = ADC_BITWIDTH_DEFAULT,
    };
    if (adc_cali_create_scheme_curve_fitting(&cali_cfg, &adc->cali) != ESP_OK) {
        adc->cali = NULL; /* no eFuse data: fall back to linear scaling */
    }
#endif

    return BATT_OK;
}

void batt_port_write_en(batt_t *batt, bool level)
{
    if (batt->en_pin != GPIO_NUM_NC) {
        gpio_set_level(batt->en_pin, level ? 1 : 0);
    }
}

batt_status_t batt_port_read_mv(batt_t *batt, uint32_t *adc_mv)
{
    int raw = 0;
    if (adc_oneshot_read(batt->adc.unit, batt->adc.channel, &raw) != ESP_OK) {
        return BATT_ERR_ADC;
    }

    if (batt->adc.cali != NULL) {
        int mv = 0;
        if (adc_cali_raw_to_voltage(batt->adc.cali, raw, &mv) != ESP_OK) {
            return BATT_ERR_ADC;
        }
        *adc_mv = (mv > 0) ? (uint32_t)mv : 0U;
    } else {
        *adc_mv = ((uint32_t)raw * BATT_ESP_MAX_INPUT_MV + BATT_ESP_RAW_MAX / 2U) / BATT_ESP_RAW_MAX;
    }
    return BATT_OK;
}

uint32_t batt_port_max_input_mv(const batt_t *batt)
{
    (void)batt;
    return BATT_ESP_MAX_INPUT_MV;
}

void batt_port_delay_ms(uint32_t ms)
{
    TickType_t ticks = pdMS_TO_TICKS(ms);
    if (ticks * portTICK_PERIOD_MS < ms) {
        ticks++; /* Round up to whole ticks so the settle time is never cut short. */
    }
    vTaskDelay(ticks > 0 ? ticks : 1);
}

#endif /* BATT_PLATFORM_ESP32 */
