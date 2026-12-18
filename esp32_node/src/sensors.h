/**
 * @file sensors.h
 * @brief ESP32 node sensor task, reads all sensors & hands the results 2 the lora loop
 */
 
#pragma once

#include <stdbool.h>
#include "itf.h"

// pins, see docs/pin_connection_esp32_node.md
#define MQ2_EN_GPIO         17     // MOSFET gate, powers the MQ-2 heater
#define MQ2_EN_ACTIVE_HIGH  1      // N-MOSFET on the low side
#define MQ2_ADC_GPIO        1      // ADC1_CH0, MQ-2 A0 through the divider
#define MQ2_DIV_TOP_OHM     10000U // MQ-2 A0 -> GPIO1
#define MQ2_DIV_BOTTOM_OHM  15000U // GPIO1 -> GND, 5 V on A0 -> 3.0 V, the S3 adc reads ~3.1 V max
#define MQ2_WARMUP_MS       30000U // readings mean nothing b4 that

#define BATT_EN_GPIO        18     // MOSFET gate, connects the battery divider
#define BATT_ADC_GPIO       2      // ADC1_CH1
#define BATT_DIV_R1_OHM     100000U
#define BATT_DIV_R2_OHM     100000U
#define BATT_CELLS          1U

#define DS18B20_GPIO        16     // 1-Wire, 4.7k pull-up 2 3V3

#define FLAME_GPIO_0        4
#define FLAME_GPIO_1        5
#define FLAME_GPIO_2        6
#define FLAME_GPIO_3        7
#define FLAME_ACTIVE_LEVEL  1      // HW-484 D0 goes HIGH on flame

// analog mic (A0 out, 3V3), gunshot & chainsaw detection w/ FFT, see common/mic_detect.h
#define MIC_ADC_GPIO        8      // ADC1_CH7, free & not a strapping pin
#define MIC_ALARM_TX_GAP_MS 5000U  // shot / chainsaw goes out right away, max once per 5 s

#define SENSOR_POLL_MS      500U   // flame sensors
#define SENSOR_PERIOD_MS    30000U // full measurement
#define GPS_RESEND_CYCLES   10U    // position goes out on the 1st fix, then every 10 periods

/** @brief inits the sensor hw & starts the sensor & mic tasks */
void sensors_start(void);

/**
 * @brief takes a measurement 4 the radio, non-blocking
 * @param out filled on true
 * @return true if a new measurement was waiting
 */
bool sensors_get_measurement(measurement_t *out);

/**
 * @brief takes a GPS position 4 the radio, non-blocking
 * @param out filled on true
 * @return true if a new position was waiting
 */
bool sensors_get_localization(localization_t *out);
