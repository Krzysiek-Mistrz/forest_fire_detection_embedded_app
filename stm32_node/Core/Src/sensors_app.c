/**
 * @file sensors_app.c
 * @brief STM32 node sensor task: flame, smoke, temp, battery, mic & the GPS device
 *
 * ADC1 & USART1 r inited here by hand (not in CubeMX), so regenerating the project doesnt touch them.
 * If u enable them in CubeMX, delete the init code below or u get a duplicate HAL_ADC_MspInit.
 * Mic = own low prio task (FFT every 20 ms), the sensor task takes its summary w/ every measurement.
 * GPS device = plugged into the DS18B20 line once at install, the node remembers the position & keeps sending it.
 */
#include "sensors_app.h"
#include <string.h>
#include "main.h"
#include "cmsis_os.h"
#include "logger.h"
#include "measurement.h"
#include "temp_ds18b20.h"
#include "ds18b20_port_stm32.h"
#include "gps_onewire_read.h"
#include "batt_sense.h"
#include "batt_port_stm32.h"
#include "mic_detect.h"

ADC_HandleTypeDef hadc1;
UART_HandleTypeDef huart1;

static osMessageQueueId_t meas_queue;
static osMessageQueueId_t loc_queue;

/**
 * @brief delay hook of both ports, osDelay lets other tasks run
 * @param ms delay in ms
 */
static void rtos_delay(uint32_t ms)
{
    osDelay(ms);
}

static ds18b20_stm32_ctx_t ds_ctx = { .huart = &huart1, .delay_ms = rtos_delay };
static ds18b20_port_t ds_port;
static ds18b20_t ds;
static bool ds_ok;
static batt_stm32_ctx_t batt_ctx = {
    .hadc       = &hadc1,
    .en_port    = BATT_EN_PORT,
    .en_pin     = BATT_EN_PIN,
    .vref_mv    = 3300U,
    .full_scale = 4095U,
    .delay_ms   = rtos_delay,
};
static batt_port_t batt_port;
static batt_t batt = {
    .r1_ohm      = BATT_DIV_R1_OHM,
    .r2_ohm      = BATT_DIV_R2_OHM,
    .s_rating    = BATT_CELLS,
    .en_polarity = BATT_EN_ACTIVE_HIGH,
    .port        = &batt_port,
};
static bool batt_ok;
static osMutexId_t adc_lock;  // ADC1 is shared by the sensor task (MQ-2, battery) & the mic task
static osMutexId_t mic_lock;  // guards mic: the mic task fills it, the sensor task takes the result
static mic_detect_t mic;
static float mic_mv[MIC_N];   // one frame in mV on the adc pin
static volatile bool mic_err; // adc failed since the last measurement

/**
 * @brief ADC1 pins 2 analog mode, called by HAL_ADC_Init()
 * @param hadc ADC handle
 */
void HAL_ADC_MspInit(ADC_HandleTypeDef *hadc)
{
    if (hadc->Instance != ADC1) {
        return;
    }

    GPIO_InitTypeDef gpio = {0};
    __HAL_RCC_ADC_CLK_ENABLE();
    __HAL_RCC_GPIOA_CLK_ENABLE();
    __HAL_RCC_GPIOB_CLK_ENABLE();
    gpio.Mode = GPIO_MODE_ANALOG_ADC_CONTROL;
    gpio.Pull = GPIO_NOPULL;
    gpio.Pin  = GPIO_PIN_3; // PA3 battery
    HAL_GPIO_Init(GPIOA, &gpio);
    gpio.Pin  = GPIO_PIN_0; // PB0 MQ-2
    HAL_GPIO_Init(GPIOB, &gpio);
    gpio.Pin  = MIC_ADC_PIN; // on A7 this takes PA2 away 4m USART2 (VCP TX)
    HAL_GPIO_Init(MIC_ADC_PORT, &gpio);
}

/** @brief ADC1: 12 bit, single conversion, software trigger, channel picked b4 each read, calibrated once */
static void adc1_init(void)
{
    hadc1.Instance                   = ADC1;
    hadc1.Init.ClockPrescaler        = ADC_CLOCK_SYNC_PCLK_DIV2; // HCLK 32 MHz / 2
    hadc1.Init.Resolution            = ADC_RESOLUTION_12B;
    hadc1.Init.DataAlign             = ADC_DATAALIGN_RIGHT;
    hadc1.Init.ScanConvMode          = ADC_SCAN_DISABLE;
    hadc1.Init.EOCSelection          = ADC_EOC_SINGLE_CONV;
    hadc1.Init.LowPowerAutoWait      = DISABLE;
    hadc1.Init.ContinuousConvMode    = DISABLE;
    hadc1.Init.NbrOfConversion       = 1;
    hadc1.Init.DiscontinuousConvMode = DISABLE;
    hadc1.Init.ExternalTrigConv      = ADC_SOFTWARE_START;
    hadc1.Init.ExternalTrigConvEdge  = ADC_EXTERNALTRIGCONVEDGE_NONE;
    hadc1.Init.DMAContinuousRequests = DISABLE;
    hadc1.Init.Overrun               = ADC_OVR_DATA_OVERWRITTEN;
    hadc1.Init.OversamplingMode      = DISABLE;

    if (HAL_ADC_Init(&hadc1) != HAL_OK) {
        Error_Handler();
    }

    if (HAL_ADCEx_Calibration_Start(&hadc1, ADC_SINGLE_ENDED) != HAL_OK) {
        Error_Handler();
    }
}

/**
 * @brief selects the pin ADC1 converts next, there is one regular rank so we swap it
 * @param channel ADC_CHANNEL_x
 * @param sampling_time ADC_SAMPLETIME_x
 * @return true on success
 */
static bool adc1_select(uint32_t channel, uint32_t sampling_time)
{
    ADC_ChannelConfTypeDef ch = {0};
    ch.Channel      = channel;
    ch.Rank         = ADC_REGULAR_RANK_1;
    ch.SamplingTime = sampling_time;
    ch.SingleDiff   = ADC_SINGLE_ENDED;
    ch.OffsetNumber = ADC_OFFSET_NONE;
    ch.Offset       = 0;

    return HAL_ADC_ConfigChannel(&hadc1, &ch) == HAL_OK;
}

/** @brief USART1 TX on PA9 as open-drain AF, the DS18B20 driver sets baud & half-duplex itself */
static void usart1_onewire_init(void)
{
    RCC_PeriphCLKInitTypeDef clk = {0};
    clk.PeriphClockSelection = RCC_PERIPHCLK_USART1;
    clk.Usart1ClockSelection = RCC_USART1CLKSOURCE_PCLK2;

    if (HAL_RCCEx_PeriphCLKConfig(&clk) != HAL_OK) {
        Error_Handler();
    }

    __HAL_RCC_USART1_CLK_ENABLE();
    __HAL_RCC_GPIOA_CLK_ENABLE();
    GPIO_InitTypeDef gpio = {0};
    gpio.Pin       = GPIO_PIN_9;
    gpio.Mode      = GPIO_MODE_AF_OD; // 4.7k pull-up 2 3V3 is external
    gpio.Pull      = GPIO_NOPULL;
    gpio.Speed     = GPIO_SPEED_FREQ_HIGH;
    gpio.Alternate = GPIO_AF7_USART1;
    HAL_GPIO_Init(GPIOA, &gpio);
    huart1.Instance = USART1;
}

/** @brief MOSFET gates as push-pull outputs, MQ-2 starts ON (warm-up), battery divider OFF */
static void mosfet_pins_init(void)
{
    GPIO_InitTypeDef gpio = {0};
    __HAL_RCC_GPIOA_CLK_ENABLE();
    HAL_GPIO_WritePin(MQ2_EN_PORT, MQ2_EN_PIN, MQ2_EN_ACTIVE_HIGH ? GPIO_PIN_SET : GPIO_PIN_RESET);
    HAL_GPIO_WritePin(BATT_EN_PORT, BATT_EN_PIN, GPIO_PIN_RESET);
    gpio.Mode  = GPIO_MODE_OUTPUT_PP;
    gpio.Pull  = GPIO_NOPULL;
    gpio.Speed = GPIO_SPEED_FREQ_LOW;
    gpio.Pin   = MQ2_EN_PIN;
    HAL_GPIO_Init(MQ2_EN_PORT, &gpio);
    gpio.Pin   = BATT_EN_PIN;
    HAL_GPIO_Init(BATT_EN_PORT, &gpio);
}

void sensors_hw_init(void)
{
    mosfet_pins_init();
#if MIC_ON_A7
    LOG("mic on A7 (PA2 = VCP TX) -> logs stop here, 4 logs move the mic 2 A0 & set MIC_ON_A7 0\r\n");
    osDelay(20); // let the line leave the uart b4 PA2 turns analog
#endif
    adc1_init();
    usart1_onewire_init();
}

/**
 * @brief reads the 4 flame sensors (PB1, PB6, PB7, PA7)
 * @return bit i set when sensor i sees flame
 */
static uint8_t read_fire(void)
{
    int levels[FLAME_SENSOR_COUNT] = {
        HAL_GPIO_ReadPin(GPIOB, GPIO_PIN_1),
        HAL_GPIO_ReadPin(GPIOB, GPIO_PIN_6),
        HAL_GPIO_ReadPin(GPIOB, GPIO_PIN_7),
        HAL_GPIO_ReadPin(GPIOA, GPIO_PIN_7),
    };

    return meas_fire_mask(levels, FLAME_ACTIVE_LEVEL);
}

/**
 * @brief one MQ-2 sample, average of 8 conversions
 * @return smoke units, MEAS_SMOKE_ERROR on failure
 * @note caller holds adc_lock
 */
static uint8_t read_smoke(void)
{
    // long sampling 4 the high impedance divider
    if (!adc1_select(MQ2_ADC_CHANNEL, ADC_SAMPLETIME_247CYCLES_5)) {
        return MEAS_SMOKE_ERROR;
    }

    uint32_t sum = 0;

    for (int i = 0; i < 8; i++) {
        if (HAL_ADC_Start(&hadc1) != HAL_OK || HAL_ADC_PollForConversion(&hadc1, 10) != HAL_OK) {
            HAL_ADC_Stop(&hadc1);

            return MEAS_SMOKE_ERROR;
        }
        sum += HAL_ADC_GetValue(&hadc1);
        HAL_ADC_Stop(&hadc1);
    }

    uint32_t adc_mv = (sum / 8U) * 3300U / 4095U;

    return meas_smoke_from_adc_mv(adc_mv, MQ2_DIV_TOP_OHM, MQ2_DIV_BOTTOM_OHM);
}

/**
 * @brief battery voltage
 * @return mV, 0 on failure
 */
static uint16_t read_battery(void)
{
    uint32_t mv = 0;

    osMutexAcquire(adc_lock, osWaitForever);
    bool ok = batt_ok && adc1_select(BATT_ADC_CHANNEL, ADC_SAMPLETIME_247CYCLES_5) &&
              batt_read_voltage_mv(&batt, &mv) == BATT_OK;
    osMutexRelease(adc_lock);

    if (!ok) {
        return 0;
    }

    return (uint16_t)((mv > 0xFFFFU) ? 0xFFFFU : mv);
}

/**
 * @brief DS18B20 temperature, the sensor is re-inited on the next call after a failure
 * @return 0.1 degC, MEAS_TEMP_ERROR on failure
 */
static int16_t read_temp(void)
{
    if (!ds_ok) {
        ds_ok = (ds18b20_init(&ds, &ds_port) == DS18B20_OK);
        if (ds_ok) {
            ds18b20_set_resolution(&ds, DS18B20_RES_10BIT); // 0.25 degC is plenty, 188 ms instead of 750
        }
    }

    int16_t raw = 0;

    if (!ds_ok || ds18b20_start_conversion(&ds) != DS18B20_OK) {
        ds_ok = false;

        return MEAS_TEMP_ERROR;
    }

    osDelay(ds18b20_conversion_time_ms(ds.resolution));

    if (ds18b20_read_raw(&ds, &raw) != DS18B20_OK) {
        ds_ok = false;

        return MEAS_TEMP_ERROR;
    }

    return meas_temp_from_ds18b20_raw(raw);
}

/**
 * @brief captures one mic frame, MIC_N samples at MIC_FS_HZ timed by the DWT cycle counter
 * @return false if the adc failed
 */
static bool mic_capture(void)
{
    static uint16_t raw[MIC_N];
    bool ok = true;
    uint32_t period = SystemCoreClock / MIC_FS_HZ; // 2500 cycles @ 32 MHz

    osMutexAcquire(adc_lock, osWaitForever);

    // short sampling, the mic output is low impedance & we need 12.8k samples/s
    if (!adc1_select(MIC_ADC_CHANNEL, ADC_SAMPLETIME_24CYCLES_5)) {
        ok = false;
    }

    uint32_t t0 = DWT->CYCCNT;

    for (uint32_t i = 0; ok && i < MIC_N; i++) {
        while ((int32_t)(DWT->CYCCNT - (t0 + i * period)) < 0) {
        }
        if (HAL_ADC_Start(&hadc1) != HAL_OK || HAL_ADC_PollForConversion(&hadc1, 2) != HAL_OK) {
            ok = false;
            break;
        }
        raw[i] = (uint16_t)HAL_ADC_GetValue(&hadc1);
    }

    HAL_ADC_Stop(&hadc1);
    osMutexRelease(adc_lock);

    for (uint32_t i = 0; ok && i < MIC_N; i++) {
        mic_mv[i] = (float)raw[i] * (3300.0f / 4095.0f);
    }

    return ok;
}

/**
 * @brief mic task: capture + FFT per frame, lowest prio, busy-waits 4 the samples
 * @param argument unused
 */
static void MicTask(void *argument)
{
    (void)argument;

    CoreDebug->DEMCR |= CoreDebug_DEMCR_TRCENA_Msk; // cycle counter 4 the sample timing
    DWT->CYCCNT = 0;
    DWT->CTRL |= DWT_CTRL_CYCCNTENA_Msk;

    osMutexAcquire(mic_lock, osWaitForever);
    mic_detect_init(&mic);
    osMutexRelease(mic_lock);

    for (;;) {
        if (!mic_capture()) {
            mic_err = true;
        } else {
            mic_frame_t f;
            osMutexAcquire(mic_lock, osWaitForever);
            mic_detect_frame(&mic, mic_mv, osKernelGetTickCount(), &f);
            osMutexRelease(mic_lock);

            if (f.events & MIC_EV_SHOT) {
                LOG("mic: SHOT level=%d dB flat=%d%% onset=%d dB\r\n",
                    (int)f.level_db, (int)(f.flatness * 100.0f), (int)f.onset_db);
            }
            if (f.events & MIC_EV_SAW) {
                LOG("mic: CHAINSAW level=%d dB flat=%d%% peak=%d Hz\r\n",
                    (int)f.level_db, (int)(f.flatness * 100.0f), (int)f.peak_hz);
            }
        }

        osDelay(1);
    }
}

/**
 * @brief takes sound level, shots & chainsaw seconds since the last measurement
 * @param m measurement 2 fill (sound, shots, saw)
 */
static void read_mic(measurement_t *m)
{
    float level = 0.0f;
    bool saw_event = false;

    osMutexAcquire(mic_lock, osWaitForever);
    mic_detect_take(&mic, &level, &m->shots, &m->saw, &saw_event);
    osMutexRelease(mic_lock);
    m->sound = mic_err ? MEAS_SOUND_ERROR : meas_sound_from_db(level);
    mic_err = false;
}

/**
 * @brief pushes a measurement, the old one is dropped if the radio didnt take it yet
 * @param m measurement
 */
static void publish(const measurement_t *m)
{
    if (osMessageQueuePut(meas_queue, m, 0, 0) != osOK) {
        measurement_t old;
        osMessageQueueGet(meas_queue, &old, NULL, 0);
        osMessageQueuePut(meas_queue, m, 0, 0);
    }
}

/**
 * @brief polls the GPS device on the DS18B20 line & queues the node position 4 the radio
 *
 * The last fix is remembered, so the position keeps going out after the GPS device is unplugged (lost on reboot).
 * A fresh fix goes out right away, then every GPS_RESEND_CYCLES periods, so the mesh isnt flooded.
 */
static void poll_gps(void)
{
    static localization_t pos;
    static bool have_pos;
    static uint32_t cycles_since_tx = GPS_RESEND_CYCLES;
    static gps_ow_status_t last = GPS_OW_ABSENT;
    localization_t loc;
    gps_ow_status_t st = gps_ow_read(&ds_port, &loc);

    if (st != last) {
        LOG("gps: %s\r\n", st == GPS_OW_OK ? "fix" : st == GPS_OW_NO_FIX ? "device found, no fix yet" : "device gone");
        last = st;
        if (st == GPS_OW_OK) {
            cycles_since_tx = GPS_RESEND_CYCLES;
        }
    }

    if (st == GPS_OW_OK) {
        pos = loc;
        have_pos = true;
    }

    if (!have_pos || ++cycles_since_tx < GPS_RESEND_CYCLES) {
        return;
    }

    cycles_since_tx = 0;
    LOG("gps: lat=%ld lon=%ld (1e-7 deg) alt=%d m sats=%u hdop=%u\r\n",
        (long)pos.lat, (long)pos.lon, pos.alt, pos.sats, pos.hdop);

    if (osMessageQueuePut(loc_queue, &pos, 0, 0) != osOK) {
        localization_t old;
        osMessageQueueGet(loc_queue, &old, NULL, 0);
        osMessageQueuePut(loc_queue, &pos, 0, 0);
    }
}

/**
 * @brief sensor task: flame every SENSOR_POLL_MS, full measurement every SENSOR_PERIOD_MS or on an alarm
 * @param argument unused
 */
static void SensorTask(void *argument)
{
    (void)argument;
    sensors_hw_init();
    // we fill the ports here, the ctx structs above hold the uart, the adc & the enable pin
    ds18b20_stm32_port(&ds_ctx, &ds_port);
    batt_stm32_port(&batt_ctx, &batt_port);
    batt_ok = (batt_init(&batt) == BATT_OK);

    if (!batt_ok) {
        LOG("batt init error - check R1/R2\r\n");
    }

    static const osThreadAttr_t mic_attr = {
        .name       = "mic",
        .stack_size = 256 * 4,
        .priority   = (osPriority_t)osPriorityLow, // below everything else, busy-waits 4 the samples
    };

    if (osThreadNew(MicTask, NULL, &mic_attr) == NULL) {
        LOG("mic task not started - out of heap\r\n");
        mic_err = true;
    }

    uint32_t boot = osKernelGetTickCount();
    uint32_t last_full = boot - SENSOR_PERIOD_MS;
    uint8_t last_fire = 0;

    for (;;) {
        uint8_t fire = read_fire();
        uint32_t now = osKernelGetTickCount();

        bool mic_alarm = mic_detect_pending(&mic) && now - last_full >= MIC_ALARM_TX_GAP_MS;

        // flame change, shot or chainsaw -> send right away
        if (fire != last_fire || mic_alarm || now - last_full >= SENSOR_PERIOD_MS) {
            measurement_t m = {0};
            m.fire     = fire;
            m.battery  = read_battery();
            m.temp     = read_temp();
            m.humidity = MEAS_HUMIDITY_NONE;
            // MQ-2 reading is garbage during warm-up -> 0
            if (now - boot >= MQ2_WARMUP_MS) {
                osMutexAcquire(adc_lock, osWaitForever);
                m.smoke = read_smoke();
                osMutexRelease(adc_lock);
            }
            read_mic(&m);
            publish(&m);
            LOG("meas: batt=%u mV temp=%d dC fire=0x%X smoke=%u sound=%d dB shots=%u saw=%u s\r\n",
                m.battery, m.temp, m.fire, m.smoke, (int)m.sound - MEAS_SOUND_OFFSET_DB, m.shots, m.saw);
            poll_gps();
            last_fire = fire;
            last_full = now;
        }

        osDelay(SENSOR_POLL_MS);
    }
}

void sensors_app_start(void)
{
    static const osThreadAttr_t attr = {
        .name       = "sensors",
        .stack_size = 384 * 4,
        .priority   = (osPriority_t)osPriorityBelowNormal,
    };

    meas_queue = osMessageQueueNew(2, sizeof(measurement_t), NULL);
    loc_queue  = osMessageQueueNew(1, sizeof(localization_t), NULL);
    adc_lock   = osMutexNew(NULL);
    mic_lock   = osMutexNew(NULL);

    if (meas_queue == NULL || loc_queue == NULL || adc_lock == NULL || mic_lock == NULL ||
        osThreadNew(SensorTask, NULL, &attr) == NULL) {
        Error_Handler();
    }
}

bool sensors_get_measurement(measurement_t *out)
{
    return meas_queue != NULL && osMessageQueueGet(meas_queue, out, NULL, 0) == osOK;
}

bool sensors_get_localization(localization_t *out)
{
    return loc_queue != NULL && osMessageQueueGet(loc_queue, out, NULL, 0) == osOK;
}
