/**
 * @file sensors_app.h
 * @brief STM32 node sensor task, reads all sensors & hands the results 2 the lora task
 */
#ifndef SENSORS_APP_H
#define SENSORS_APP_H

#include <stdbool.h>
#include "itf.h"

#ifdef __cplusplus
extern "C" {
#endif

// pins, see docs/pin_connection_stm32_node.md
#define MQ2_EN_PORT         GPIOA          // MOSFET gate, powers the MQ-2 heater
#define MQ2_EN_PIN          GPIO_PIN_1     // PA1 (A1)
#define MQ2_EN_ACTIVE_HIGH  1              // N-MOSFET on the low side
#define MQ2_ADC_CHANNEL     ADC_CHANNEL_15 // PB0 (D3), MQ-2 A0 through the divider
#define MQ2_DIV_TOP_OHM     10000U         // MQ-2 A0 -> PB0
#define MQ2_DIV_BOTTOM_OHM  20000U         // PB0 -> GND, 5 V on A0 -> 3.33 V
#define MQ2_WARMUP_MS       30000U         // readings mean nothing b4 that

#define BATT_EN_PORT        GPIOA          // MOSFET gate, connects the battery divider
#define BATT_EN_PIN         GPIO_PIN_10    // PA10 (D0)
#define BATT_ADC_CHANNEL    ADC_CHANNEL_8  // PA3 (A2)
#define BATT_DIV_R1_OHM     100000U        // pack+ -> PA3
#define BATT_DIV_R2_OHM     100000U        // PA3 -> GND, 4.2 V -> 2.1 V
#define BATT_CELLS          1U

#define FLAME_ACTIVE_LEVEL  1              // HW-484 D0 goes HIGH on flame

// analog mic (A0 out, 3V3), gunshot & chainsaw detection w/ FFT, see common/mic_detect.h
// A7 is PA2 = ST-LINK VCP TX (SB2 ON), so the mic on A7 kills the USB logs once the sensor task starts.
// 4 logs move the wire 2 A0 (PA0) & set MIC_ON_A7 0
#define MIC_ON_A7           1
#if MIC_ON_A7
#define MIC_ADC_PORT        GPIOA
#define MIC_ADC_PIN         GPIO_PIN_2     // PA2 (A7)
#define MIC_ADC_CHANNEL     ADC_CHANNEL_7  // ADC1_IN7
#else
#define MIC_ADC_PORT        GPIOA
#define MIC_ADC_PIN         GPIO_PIN_0     // PA0 (A0)
#define MIC_ADC_CHANNEL     ADC_CHANNEL_5  // ADC1_IN5
#endif
#define MIC_ALARM_TX_GAP_MS 5000U          // shot / chainsaw goes out right away, max once per 5 s

#define SENSOR_POLL_MS      500U           // flame sensors
#define SENSOR_PERIOD_MS    30000U         // full measurement
#define GPS_RESEND_CYCLES   10U            // position goes out on the 1st fix, then every 10 periods

/** @brief inits ADC1, USART1 (1-Wire) & the MOSFET pins, called by the sensor task itself */
void sensors_hw_init(void);

/** @brief creates the queues & the sensor task, call it 4m MX_FREERTOS_Init() */
void sensors_app_start(void);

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

#ifdef __cplusplus
}
#endif

#endif // SENSORS_APP_H
