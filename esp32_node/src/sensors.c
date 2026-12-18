/**
 * @file sensors.c
 * @brief ESP32 node sensor task: flame, smoke, temp, battery, mic & the GPS device
 * Mic = own low prio task on core 1 (FFT every 20 ms), the sensor task takes its summary w/ every measurement.
 * GPS device = plugged into the DS18B20 line once at install, the node remembers the position & keeps sending it.
 */
 
#include "sensors.h"
#include "batt_sense.h"
#include "batt_port_esp32.h"
#include "temp_ds18b20.h"
#include "ds18b20_port_esp32.h"
#include "gps_onewire_read.h"
#include "measurement.h"
#include "mic_detect.h"
#include "driver/gpio.h"
#include "esp_adc/adc_cali.h"
#include "esp_adc/adc_cali_scheme.h"
#include "esp_adc/adc_oneshot.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/semphr.h"
#include "freertos/task.h"

static const char *TAG = "sensors";

static QueueHandle_t meas_queue;
static QueueHandle_t loc_queue;
static adc_oneshot_unit_handle_t adc1;
static adc_channel_t mq2_channel;
static adc_cali_handle_t mq2_cali;
static ds18b20_esp32_ctx_t ds_ctx = {
    .pin             = DS18B20_GPIO,
    .internal_pullup = false,
    .lock            = portMUX_INITIALIZER_UNLOCKED,
};
static ds18b20_port_t ds_port;
static ds18b20_t ds;
static bool ds_ok;
static batt_esp32_ctx_t batt_ctx = {
    .adc_pin = BATT_ADC_GPIO,
    .en_pin  = BATT_EN_GPIO,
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
static SemaphoreHandle_t adc_lock; // ADC1 is shared by the sensor task (MQ-2, battery) & the mic task
static adc_channel_t mic_channel;
static adc_cali_handle_t mic_cali;
static SemaphoreHandle_t mic_lock; // guards mic: the mic task fills it, the sensor task takes the result
static mic_detect_t mic;
static float mic_mv[MIC_N];        // one frame in mV on the adc pin
static volatile bool mic_err;      // adc failed since the last measurement

/**
 * @brief time since boot
 * @return ms
 */
static uint32_t millis(void)
{
    return (uint32_t)(esp_timer_get_time() / 1000);
}

/** @brief flame inputs, MQ-2 MOSFET (ON 4 warm-up) & the ADC1 unit shared by MQ-2, battery & mic */
static void sensors_hw_init(void)
{
    gpio_config_t in = {
        .pin_bit_mask = (1ULL << FLAME_GPIO_0) | (1ULL << FLAME_GPIO_1) |
                        (1ULL << FLAME_GPIO_2) | (1ULL << FLAME_GPIO_3),
        .mode         = GPIO_MODE_INPUT,
        .pull_up_en   = GPIO_PULLUP_DISABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type    = GPIO_INTR_DISABLE,
    };
    gpio_config(&in);

    gpio_config_t out = {
        .pin_bit_mask = 1ULL << MQ2_EN_GPIO,
        .mode         = GPIO_MODE_OUTPUT,
        .intr_type    = GPIO_INTR_DISABLE,
    };
    gpio_set_level(MQ2_EN_GPIO, MQ2_EN_ACTIVE_HIGH ? 1 : 0);
    gpio_config(&out);

    // a unit can be created only once, so the battery gets the same handle in batt_esp32_ctx_t::unit
    adc_oneshot_unit_init_cfg_t unit_cfg = { .unit_id = ADC_UNIT_1, .ulp_mode = ADC_ULP_MODE_DISABLE };
    ESP_ERROR_CHECK(adc_oneshot_new_unit(&unit_cfg, &adc1));
    batt_ctx.unit = adc1;

    adc_unit_t unit;
    ESP_ERROR_CHECK(adc_oneshot_io_to_channel(MQ2_ADC_GPIO, &unit, &mq2_channel));
    adc_oneshot_chan_cfg_t chan_cfg = { .atten = ADC_ATTEN_DB_12, .bitwidth = ADC_BITWIDTH_DEFAULT };
    ESP_ERROR_CHECK(adc_oneshot_config_channel(adc1, mq2_channel, &chan_cfg));
    adc_cali_curve_fitting_config_t cali_cfg = {
        .unit_id  = ADC_UNIT_1,
        .chan     = mq2_channel,
        .atten    = ADC_ATTEN_DB_12,
        .bitwidth = ADC_BITWIDTH_DEFAULT,
    };
    if (adc_cali_create_scheme_curve_fitting(&cali_cfg, &mq2_cali) != ESP_OK) {
        mq2_cali = NULL; // no eFuse data -> linear fallback in adc_raw_to_mv()
    }

    ESP_ERROR_CHECK(adc_oneshot_io_to_channel(MIC_ADC_GPIO, &unit, &mic_channel));
    ESP_ERROR_CHECK(adc_oneshot_config_channel(adc1, mic_channel, &chan_cfg));
    cali_cfg.chan = mic_channel;
    if (adc_cali_create_scheme_curve_fitting(&cali_cfg, &mic_cali) != ESP_OK) {
        mic_cali = NULL;
    }
}

/**
 * @brief raw ADC value -> mV
 * @param cali calibration, NULL = linear fallback
 * @param raw raw value
 * @return mV on the pin
 */
static int adc_raw_to_mv(adc_cali_handle_t cali, int raw)
{
    int mv = 0;

    if (cali == NULL || adc_cali_raw_to_voltage(cali, raw, &mv) != ESP_OK) {
        mv = raw * 3100 / 4095;
    }

    return mv;
}

/**
 * @brief reads the 4 flame sensors (GPIO4..7)
 * @return bit i set when sensor i sees flame
 */
static uint8_t read_fire(void)
{
    int levels[FLAME_SENSOR_COUNT] = {
        gpio_get_level(FLAME_GPIO_0),
        gpio_get_level(FLAME_GPIO_1),
        gpio_get_level(FLAME_GPIO_2),
        gpio_get_level(FLAME_GPIO_3),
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
    int sum = 0;

    for (int i = 0; i < 8; i++) {
        int raw = 0;
        if (adc_oneshot_read(adc1, mq2_channel, &raw) != ESP_OK) {
            return MEAS_SMOKE_ERROR;
        }
        sum += raw;
    }

    int mv = adc_raw_to_mv(mq2_cali, sum / 8);

    return meas_smoke_from_adc_mv((uint32_t)mv, MQ2_DIV_TOP_OHM, MQ2_DIV_BOTTOM_OHM);
}

/**
 * @brief battery voltage
 * @return mV, 0 on failure
 */
static uint16_t read_battery(void)
{
    uint32_t mv = 0;

    xSemaphoreTake(adc_lock, portMAX_DELAY);
    bool ok = batt_ok && batt_read_voltage_mv(&batt, &mv) == BATT_OK;
    xSemaphoreGive(adc_lock);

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

    vTaskDelay(pdMS_TO_TICKS(ds18b20_conversion_time_ms(ds.resolution)) + 1);

    if (ds18b20_read_raw(&ds, &raw) != DS18B20_OK) {
        ds_ok = false;

        return MEAS_TEMP_ERROR;
    }

    return meas_temp_from_ds18b20_raw(raw);
}

/**
 * @brief captures one mic frame, MIC_N samples at MIC_FS_HZ timed w/ esp_timer
 * @return false if the adc failed
 */
static bool mic_capture(void)
{
    static int raw[MIC_N];
    bool ok = true;

    xSemaphoreTake(adc_lock, portMAX_DELAY);
    int64_t t0 = esp_timer_get_time();

    for (uint32_t i = 0; i < MIC_N; i++) {
        int64_t due = t0 + ((int64_t)i * 1000000) / MIC_FS_HZ;
        while (esp_timer_get_time() < due) {
        }
        if (adc_oneshot_read(adc1, mic_channel, &raw[i]) != ESP_OK) {
            ok = false;
            break;
        }
    }

    int64_t took = esp_timer_get_time() - t0;
    xSemaphoreGive(adc_lock);

    // late samples would put the FFT bins in the wrong place
    if (ok && took > (int64_t)MIC_N * 1000000 / MIC_FS_HZ * 5 / 4) {
        static bool warned;
        if (!warned) {
            ESP_LOGW(TAG, "mic: frame took %lld us, adc 2 slow 4 %u Hz", (long long)took, (unsigned)MIC_FS_HZ);
            warned = true;
        }
    }

    for (uint32_t i = 0; ok && i < MIC_N; i++) {
        mic_mv[i] = (float)adc_raw_to_mv(mic_cali, raw[i]);
    }

    return ok;
}

/**
 * @brief mic task: capture + FFT per frame, core 1, lowest prio
 * @param arg unused
 */
static void mic_task(void *arg)
{
    (void)arg;

    for (;;) {
        if (!mic_capture()) {
            mic_err = true;
        } else {
            mic_frame_t f;
            xSemaphoreTake(mic_lock, portMAX_DELAY);
            mic_detect_frame(&mic, mic_mv, millis(), &f);
            xSemaphoreGive(mic_lock);

            if (f.events & MIC_EV_SHOT) {
                ESP_LOGW(TAG, "mic: SHOT level=%.1f dB flat=%.2f onset=%.1f dB", f.level_db, f.flatness, f.onset_db);
            }
            if (f.events & MIC_EV_SAW) {
                ESP_LOGW(TAG, "mic: CHAINSAW level=%.1f dB flat=%.2f peak=%.0f Hz", f.level_db, f.flatness, f.peak_hz);
            }
        }

        vTaskDelay(1); // the idle task of core 1 must run, else the task watchdog barks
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

    xSemaphoreTake(mic_lock, portMAX_DELAY);
    mic_detect_take(&mic, &level, &m->shots, &m->saw, &saw_event);
    xSemaphoreGive(mic_lock);
    m->sound = mic_err ? MEAS_SOUND_ERROR : meas_sound_from_db(level);
    mic_err = false;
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
        ESP_LOGI(TAG, "gps: %s", st == GPS_OW_OK ? "fix" : st == GPS_OW_NO_FIX ? "device found, no fix yet" : "device gone");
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
    ESP_LOGI(TAG, "gps: lat=%ld lon=%ld (1e-7 deg) alt=%d m sats=%u hdop=%u",
             (long)pos.lat, (long)pos.lon, pos.alt, pos.sats, pos.hdop);
    xQueueOverwrite(loc_queue, &pos);
}

/**
 * @brief sensor task: flame every SENSOR_POLL_MS, full measurement every SENSOR_PERIOD_MS or on an alarm
 * @param arg unused
 */
static void sensor_task(void *arg)
{
    (void)arg;
    // we fill the ports here, the ctx structs above hold the pins & the shared ADC unit
    ds18b20_esp32_port(&ds_ctx, &ds_port);
    batt_esp32_port(&batt_ctx, &batt_port);
    batt_ok = (batt_init(&batt) == BATT_OK);

    if (!batt_ok) {
        ESP_LOGE(TAG, "batt init error - check R1/R2 & pins");
    }

    uint32_t boot = millis();
    uint32_t last_full = boot - SENSOR_PERIOD_MS;
    uint8_t last_fire = 0;

    for (;;) {
        uint8_t fire = read_fire();
        uint32_t now = millis();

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
                xSemaphoreTake(adc_lock, portMAX_DELAY);
                m.smoke = read_smoke();
                xSemaphoreGive(adc_lock);
            }
            read_mic(&m);
            xQueueOverwrite(meas_queue, &m); // radio didnt take the old one yet -> newest wins
            ESP_LOGI(TAG, "meas: batt=%u mV temp=%d dC fire=0x%X smoke=%u sound=%d dB shots=%u saw=%u s",
                     m.battery, m.temp, m.fire, m.smoke, (int)m.sound - MEAS_SOUND_OFFSET_DB, m.shots, m.saw);
            poll_gps();
            last_fire = fire;
            last_full = now;
        }

        vTaskDelay(pdMS_TO_TICKS(SENSOR_POLL_MS));
    }
}

void sensors_start(void)
{
    meas_queue = xQueueCreate(1, sizeof(measurement_t));
    loc_queue  = xQueueCreate(1, sizeof(localization_t));
    adc_lock   = xSemaphoreCreateMutex();
    mic_lock   = xSemaphoreCreateMutex();
    mic_detect_init(&mic);
    sensors_hw_init();
    xTaskCreate(sensor_task, "sensors", 4096, NULL, tskIDLE_PRIORITY + 2, NULL);
    xTaskCreatePinnedToCore(mic_task, "mic", 4096, NULL, tskIDLE_PRIORITY + 1, NULL, 1);
}

bool sensors_get_measurement(measurement_t *out)
{
    return meas_queue != NULL && xQueueReceive(meas_queue, out, 0) == pdTRUE;
}

bool sensors_get_localization(localization_t *out)
{
    // xqueuereceive stiores in out pointer and loc_queue is the queue handle for localization_t type
    // basically xqueuereceive tries to receive an item from the queue and store it in the out pointer
    return loc_queue != NULL && xQueueReceive(loc_queue, out, 0) == pdTRUE;
}
