/**
 * @file    batt_sense.c
 * @brief   Battery sensing - platform independent part.
 *
 * Divider scaling, sample averaging, enable-pin polarity and the Li-Ion SoC curve.
 * Talks to the hardware only through the batt_port_* functions of the selected backend.
 * Public functions are documented in batt_sense.h.
 */

#include "batt_sense.h"

#include <stddef.h>

/** @brief Number of points in ::ocv_table (0 %, 5 %, ... 100 %). */
#define OCV_POINTS   21U
/** @brief SoC step between two table points, in percent. */
#define OCV_STEP_PCT 5U

/**
 * @brief Typical Li-Ion open-circuit voltage per cell in mV, index i = i * 5 % SoC.
 *
 * Generic 18650-style curve: flat plateau around 3.7-3.9 V, steep knee below 3.6 V.
 */
static const uint16_t ocv_table[OCV_POINTS] = {
    3000, 3450, 3610, 3690, 3730, 3750, 3770, 3790, 3800, 3820, /*  0 .. 45 % */
    3840, 3850, 3870, 3910, 3950, 3980, 4020, 4080, 4110, 4150, /* 50 .. 95 % */
    4200,                                                       /* 100 %     */
};

/**
 * @brief  Switches the divider MOSFET on or off, honouring the pin polarity.
 * @param  batt  Module description.
 * @param  on    true = divider connected.
 */
static void divider_enable(batt_t *batt, bool on)
{
    bool active_high = (batt->en_polarity == BATT_EN_ACTIVE_HIGH);
    batt_port_write_en(batt, on ? active_high : !active_high);
}

uint16_t batt_soc_from_cell_mv(uint32_t cell_mv)
{
    if (cell_mv <= ocv_table[0]) {
        return 0;
    }
    if (cell_mv >= ocv_table[OCV_POINTS - 1]) {
        return (uint16_t)BATT_SOC_FULL;
    }

    uint32_t i = 0;
    while (cell_mv >= ocv_table[i + 1]) {
        i++;
    }

    uint32_t lo   = ocv_table[i];
    uint32_t span = (uint32_t)ocv_table[i + 1] - lo;
    uint32_t base = i * OCV_STEP_PCT * BATT_SOC_ONE_PCT;
    uint32_t frac = (OCV_STEP_PCT * BATT_SOC_ONE_PCT * (cell_mv - lo) + span / 2U) / span;

    return (uint16_t)(base + frac);
}

batt_status_t batt_init(batt_t *batt)
{
    if (batt == NULL || batt->r1_ohm == 0 || batt->r2_ohm == 0 || batt->s_rating == 0) {
        return BATT_ERR_ARG;
    }

    batt_status_t st = batt_port_init(batt);
    if (st != BATT_OK) {
        return st;
    }
    divider_enable(batt, false);

    /* A full pack must stay inside the ADC input range. */
    uint64_t full_pack_mv = (uint64_t)batt->s_rating * BATT_CELL_FULL_MV;
    uint64_t adc_full_mv  = full_pack_mv * batt->r2_ohm / ((uint64_t)batt->r1_ohm + batt->r2_ohm);
    if (adc_full_mv > batt_port_max_input_mv(batt)) {
        return BATT_ERR_ARG;
    }
    return BATT_OK;
}

batt_status_t batt_read_voltage_mv(batt_t *batt, uint32_t *pack_mv)
{
    if (batt == NULL || pack_mv == NULL) {
        return BATT_ERR_ARG;
    }

    divider_enable(batt, true);
    batt_port_delay_ms(BATT_SETTLE_MS);

    uint32_t sum = 0;
    batt_status_t st = BATT_OK;
    for (uint32_t i = 0; i < BATT_ADC_SAMPLES; i++) {
        uint32_t mv = 0;
        st = batt_port_read_mv(batt, &mv);
        if (st != BATT_OK) {
            break;
        }
        sum += mv;
    }

    divider_enable(batt, false);
    if (st != BATT_OK) {
        return st;
    }

    uint64_t adc_mv = (sum + BATT_ADC_SAMPLES / 2U) / BATT_ADC_SAMPLES;
    uint64_t total  = (uint64_t)batt->r1_ohm + batt->r2_ohm;
    *pack_mv = (uint32_t)((adc_mv * total + batt->r2_ohm / 2U) / batt->r2_ohm);
    return BATT_OK;
}

batt_status_t batt_read(batt_t *batt, uint32_t *pack_mv, uint16_t *soc)
{
    uint32_t mv = 0;
    batt_status_t st = batt_read_voltage_mv(batt, &mv);
    if (st != BATT_OK) {
        return st;
    }

    if (pack_mv != NULL) {
        *pack_mv = mv;
    }
    if (soc != NULL) {
        *soc = batt_soc_from_cell_mv(mv / batt->s_rating);
    }
    return BATT_OK;
}

batt_status_t batt_read_soc(batt_t *batt, uint16_t *soc)
{
    if (soc == NULL) {
        return BATT_ERR_ARG;
    }
    return batt_read(batt, NULL, soc);
}
