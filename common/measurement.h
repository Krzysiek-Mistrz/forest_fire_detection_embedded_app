/**
 * @file measurement.h
 * @brief raw reading -> measurement_t unit conversions, same on STM32 & ESP32
 */
#pragma once

#include <stdint.h>
#include "itf.h"

#define MEAS_HUMIDITY_NONE   0xFFFF
#define MEAS_TEMP_ERROR      INT16_MIN
#define MEAS_SMOKE_ERROR     0xFF
#define MEAS_SMOKE_STEP_MV   20U  // 1 smoke unit = 20 mV on MQ-2 A0
#define MEAS_SOUND_ERROR     0xFF
#define MEAS_SOUND_OFFSET_DB 40   // sound = dB re 1 mV RMS + 40

#define FLAME_SENSOR_COUNT   4

/**
 * @brief DS18B20 raw (1/16 degC) 2 0.1 degC, rounded
 * @param raw DS18B20 reading, 0x0191 (25.0625) -> 251
 * @return temp in 0.1 degC
 */
static inline int16_t meas_temp_from_ds18b20_raw(int16_t raw)
{
    int32_t t = (int32_t)raw * 10;

    return (int16_t)((t >= 0) ? (t + 8) / 16 : (t - 8) / 16);
}

/**
 * @brief adc pin voltage 2 smoke units
 * @param adc_mv voltage on the adc pin (after the 5V -> 3V3 divider)
 * @param r_top divider resistor MQ-2 A0 -> adc pin
 * @param r_bottom divider resistor adc pin -> GND
 * @return MQ-2 A0 in 20 mV steps, 0xFE max (0xFF = error)
 */
static inline uint8_t meas_smoke_from_adc_mv(uint32_t adc_mv, uint32_t r_top, uint32_t r_bottom)
{
    uint32_t a0_mv = adc_mv * (r_top + r_bottom) / r_bottom;
    uint32_t units = a0_mv / MEAS_SMOKE_STEP_MV;

    return (uint8_t)((units >= MEAS_SMOKE_ERROR) ? (MEAS_SMOKE_ERROR - 1) : units);
}

/**
 * @brief mic band level 2 sound units
 * @param level_db level in dB re 1 mV RMS
 * @return dB + 40, rounded, 0xFE max (0xFF = error)
 */
static inline uint8_t meas_sound_from_db(float level_db)
{
    float u = level_db + (float)MEAS_SOUND_OFFSET_DB + 0.5f;

    if (u <= 0.0f) {
        return 0;
    }

    return (uint8_t)((u >= (float)MEAS_SOUND_ERROR) ? (MEAS_SOUND_ERROR - 1) : u);
}

/**
 * @brief flame sensor levels 2 the fire bitmask
 * @param levels D0 level of each sensor
 * @param active_level level that means flame (HW-484: HIGH)
 * @return bit i set when sensor i sees flame
 */
static inline uint8_t meas_fire_mask(const int levels[FLAME_SENSOR_COUNT], int active_level)
{
    uint8_t mask = 0;

    for (int i = 0; i < FLAME_SENSOR_COUNT; i++) {
        if (levels[i] == active_level) {
            mask |= (uint8_t)(1U << i);
        }
    }

    return mask;
}
