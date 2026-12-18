/**
 * @file main.cpp
 * @brief GPS device (ESP32 DevKit V1 + NEO-M8N): plug it into a node's DS18B20 1-Wire line (GND + DQ) once at
 * install & the node learns its position
 *
 * core 0: reads NMEA 4m the GPS on UART2, parses it w/ TinyGPSPlus, keeps the last fix as a ready 1-Wire frame
 *         (common/gps_onewire.h) & prints a status line every few s
 * core 1: 1-Wire slave emulation & nothing else, runs w/ interrupts off (polls the pin & the cycle counter),
 *         so the slot timing is exact
 *
 * wiring: GPS TX -> GPIO17, GPS RX -> GPIO16, GPS VCC -> 3V3, GPS GND -> GND,
 *         GPIO4 (D4) -> node DQ (STM32 PA9 / ESP32 node GPIO16), GND -> node GND, NO VCC.
 *         The node already has the 4.7k pull-up, GPIO4 is open-drain & only ever pulls low
 */

#include <cstdint>
#include <cstdio>
#include <cstring>

#include "driver/gpio.h"
#include "driver/uart.h"
#include "esp_cpu.h"
#include "esp_rom_sys.h"
#include "esp_attr.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "soc/gpio_reg.h"
#include "soc/soc.h"

#include "TinyGPSPlus.h"
#include "gps_onewire.h"

#define GPS_UART         UART_NUM_2
#define GPS_BAUD         9600
#define GPS_RX_PIN       17   // GPS TX lands here (checked w/ the boot probe)
#define GPS_TX_PIN       16   // -> GPS RX, the M8N talks w/o config
#define OW_PIN           4    // D4 on the DevKit V1, not a strapping pin
#define FIX_MAX_AGE_MS   5000 // older fix -> "no fix" 2 the node
#define STATUS_PERIOD_MS 5000
#define ECHO_NMEA        0    // 1 = dump raw NMEA on the USB console

// 1-Wire slave timing in us. Master = STM32 USART (8.7 us read / write-1 low, 78 us write-0, 520 us reset) or the
// ESP32 node bit-bang (6 / 60 / 480 us), both sample reads at 13..15 us
#define OW_GLITCH_US      1   // shorter lows r noise
#define OW_WRITE0_MIN_US  30  // low longer than this = master wrote 0
#define OW_RESET_MIN_US   300 // low longer than this = reset pulse
#define OW_PRESENCE_WAIT  20  // reset released -> presence starts (spec 15..60)
#define OW_PRESENCE_LEN   120 // presence pulse length (spec 60..240)
#define OW_READ0_HOLD_US  30  // we answer a 0 in a read slot by holding DQ low this long

static TinyGPSPlus gps;

static gps_ow_frame_t frames[2]; // core 0 writes the free one & flips frame_idx, core 1 copies the current one
static uint32_t frame_idx;

static volatile uint32_t ow_resets, ow_matches, ow_reads; // core 1 counters, 4 the status line

static const uint8_t own_rom[8] = GPS_OW_ROM_INIT;
static uint32_t cyc_per_us;

/** @brief DQ level */
static inline IRAM_ATTR bool dq(void) { return (REG_READ(GPIO_IN_REG) >> OW_PIN) & 1U; }

/** @brief pulls DQ low */
static inline IRAM_ATTR void dq_low(void) { REG_WRITE(GPIO_OUT_W1TC_REG, 1U << OW_PIN); }

/** @brief releases DQ */
static inline IRAM_ATTR void dq_release(void) { REG_WRITE(GPIO_OUT_W1TS_REG, 1U << OW_PIN); }

/** @brief CPU cycle counter */
static inline IRAM_ATTR uint32_t cycles(void) { return (uint32_t)esp_cpu_get_cycle_count(); }

/**
 * @brief busy-waits until us microseconds passed since t0
 * @param t0 cycle counter at the start
 * @param us wait time
 */
static inline IRAM_ATTR void wait_until(uint32_t t0, uint32_t us)
{
    while (cycles() - t0 < us * cyc_per_us) {
    }
}

/** @brief 1-Wire slave state: idle -> ROM cmd -> ROM match -> function cmd -> tx */
enum ow_state { OW_IDLE, OW_ROM_CMD, OW_ROM_MATCH, OW_FUNC_CMD, OW_TX };

/**
 * @brief 1-Wire slave on core 1, never returns
 *
 * Answers only MATCH_ROM w/ own_rom + GPS_OW_CMD_READ_FIX, stays out of the DS18B20's way otherwise.
 * Master writes: low < OW_WRITE0_MIN_US = 1, longer = 0, LSB first. Reads: we hold DQ low 2 answer a 0.
 * @param arg unused
 */
static IRAM_ATTR void onewire_slave_task(void *arg)
{
    (void)arg;
    cyc_per_us = esp_rom_get_cpu_ticks_per_us();

    gpio_config_t cfg = {};
    cfg.pin_bit_mask = 1ULL << OW_PIN;
    cfg.mode         = GPIO_MODE_INPUT_OUTPUT_OD;
    cfg.pull_up_en   = GPIO_PULLUP_DISABLE;
    cfg.pull_down_en = GPIO_PULLDOWN_DISABLE;
    cfg.intr_type    = GPIO_INTR_DISABLE;
    gpio_config(&cfg);
    dq_release();

    // no interrupt may stretch our reaction time, the CPU1 watchdogs r off in sdkconfig.defaults
    portDISABLE_INTERRUPTS();

    ow_state state = OW_IDLE;
    uint8_t buf[sizeof(gps_ow_frame_t)];
    uint32_t nbits = 0;

    for (;;) {
        while (dq()) {
        }
        uint32_t t0 = cycles();

        // answering a 0 = keep the read slot low a bit longer
        if (state == OW_TX && !((buf[nbits >> 3] >> (nbits & 7)) & 1U)) {
            dq_low();
            wait_until(t0, OW_READ0_HOLD_US);
            dq_release();
        }

        while (!dq()) {
        }
        uint32_t t1 = cycles();
        uint32_t dur = t1 - t0;

        if (dur < OW_GLITCH_US * cyc_per_us) {
            continue;
        }

        if (dur >= OW_RESET_MIN_US * cyc_per_us) {
            wait_until(t1, OW_PRESENCE_WAIT);
            dq_low();
            wait_until(t1, OW_PRESENCE_WAIT + OW_PRESENCE_LEN);
            dq_release();
            while (!dq()) { // DS18B20 presence may still be on
            }
            ow_resets = ow_resets + 1;
            state = OW_ROM_CMD;
            nbits = 0;
            memset(buf, 0, sizeof(buf));
            continue;
        }

        if (state == OW_IDLE) {
            continue; // DS18B20 traffic, wait 4 the next reset
        }

        if (state == OW_TX) {
            if (++nbits == sizeof(gps_ow_frame_t) * 8) {
                ow_reads = ow_reads + 1;
                state = OW_IDLE;
            }
            continue;
        }

        if (dur < OW_WRITE0_MIN_US * cyc_per_us) {
            buf[nbits >> 3] |= (uint8_t)(1U << (nbits & 7));
        }
        nbits++;

        if (state == OW_ROM_CMD && nbits == 8) {
            state = (buf[0] == 0x55) ? OW_ROM_MATCH : OW_IDLE; // only MATCH_ROM
            nbits = 0;
            memset(buf, 0, sizeof(buf));
        } else if (state == OW_ROM_MATCH && nbits == 64) {
            state = (memcmp(buf, own_rom, sizeof(own_rom)) == 0) ? OW_FUNC_CMD : OW_IDLE;
            if (state == OW_FUNC_CMD) {
                ow_matches = ow_matches + 1;
            }
            nbits = 0;
            memset(buf, 0, sizeof(buf));
        } else if (state == OW_FUNC_CMD && nbits == 8) {
            if (buf[0] == GPS_OW_CMD_READ_FIX) {
                uint32_t idx = __atomic_load_n(&frame_idx, __ATOMIC_ACQUIRE);
                memcpy(buf, &frames[idx], sizeof(buf));
                state = OW_TX;
            } else {
                state = OW_IDLE;
            }
            nbits = 0;
        }
    }
}

/**
 * @brief Dallas CRC-8 (x^8 + x^5 + x^4 + 1)
 * @param data input
 * @param size number of bytes
 * @return CRC-8
 */
static uint8_t crc8(const uint8_t *data, size_t size)
{
    uint8_t crc = 0;

    for (size_t i = 0; i < size; i++) {
        uint8_t in = data[i];
        for (int j = 0; j < 8; j++) {
            uint8_t mix = (crc ^ in) & 1U;
            crc >>= 1;
            if (mix) {
                crc ^= 0x8C;
            }
            in >>= 1;
        }
    }
    return crc;
}

/** @brief builds the 1-Wire frame 4m the current TinyGPSPlus state & hands it 2 core 1 */
static void publish_fix(void)
{
    gps_ow_frame_t f = {};
    bool fix = gps.location.isValid() && gps.location.age() < FIX_MAX_AGE_MS;

    if (fix) {
        double alt = gps.altitude.isValid() ? gps.altitude.meters() : 0.0;
        uint32_t hdop = gps.hdop.isValid() ? (gps.hdop.value() + 5) / 10 : 255; // value() is 0.01 units

        f.flags    = GPS_OW_FLAG_FIX;
        f.loc.lat  = (int32_t)(gps.location.lat() * 1e7 + (gps.location.lat() >= 0 ? 0.5 : -0.5));
        f.loc.lon  = (int32_t)(gps.location.lng() * 1e7 + (gps.location.lng() >= 0 ? 0.5 : -0.5));
        f.loc.alt  = (int16_t)(alt < -32768 ? -32768 : alt > 32767 ? 32767 : alt);
        f.loc.sats = (uint8_t)(gps.satellites.value() > 255 ? 255 : gps.satellites.value());
        f.loc.hdop = (uint8_t)(hdop > 255 ? 255 : hdop);
    }

    f.crc = crc8((const uint8_t *)&f, sizeof(f) - 1);

    uint32_t next = __atomic_load_n(&frame_idx, __ATOMIC_RELAXED) ^ 1U;
    frames[next] = f;
    __atomic_store_n(&frame_idx, next, __ATOMIC_RELEASE);
}

/**
 * @brief boot-time wiring check, counts edges on the free input pins 4 1 s, GPS TX toggles at 9600 baud
 * @note UART0 RX (GPIO3) is checked too, so a GPS wired 2 the "RX0" pin shows up
 */
static void probe_gps_pin(void)
{
    static const int pins[] = { 3, 16, 17, 18, 19, 21, 22, 23, 25, 26, 27, 32, 33, 34, 35, 36, 39, 13, 14, 12, 15, 2, 5 };
    const int n = sizeof(pins) / sizeof(pins[0]);
    uint32_t edges[sizeof(pins) / sizeof(pins[0])] = {};
    int last[sizeof(pins) / sizeof(pins[0])];

    for (int i = 0; i < n; i++) {
        gpio_input_enable((gpio_num_t)pins[i]);
        last[i] = gpio_get_level((gpio_num_t)pins[i]);
    }

    for (int64_t end = esp_timer_get_time() + 1000000; esp_timer_get_time() < end;) {
        for (int i = 0; i < n; i++) {
            int lvl = gpio_get_level((gpio_num_t)pins[i]);
            edges[i] += (lvl != last[i]);
            last[i] = lvl;
        }
    }

    bool any = false;

    for (int i = 0; i < n; i++) {
        if (edges[i] > 20) {
            printf("probe: GPIO%d toggles (%lu edges/s) -> GPS TX is probably here\n", pins[i], (unsigned long)edges[i]);
            any = true;
        }
    }
    if (!any) {
        printf("probe: no pin toggles -> GPS not powered or its TX goes 2 GPIO1/TX0\n");
    }
}

/**
 * @brief GPS task on core 0: NMEA -> TinyGPSPlus -> 1-Wire frame, logs what went over the wire & a status line
 * @param arg unused
 */
static void gps_task(void *arg)
{
    (void)arg;
    probe_gps_pin();
    uart_config_t cfg = {};
    cfg.baud_rate  = GPS_BAUD;
    cfg.data_bits  = UART_DATA_8_BITS;
    cfg.parity     = UART_PARITY_DISABLE;
    cfg.stop_bits  = UART_STOP_BITS_1;
    cfg.flow_ctrl  = UART_HW_FLOWCTRL_DISABLE;
    cfg.source_clk = UART_SCLK_DEFAULT;

    ESP_ERROR_CHECK(uart_driver_install(GPS_UART, 2048, 0, 0, NULL, 0));
    ESP_ERROR_CHECK(uart_param_config(GPS_UART, &cfg));
    ESP_ERROR_CHECK(uart_set_pin(GPS_UART, GPS_TX_PIN, GPS_RX_PIN, UART_PIN_NO_CHANGE, UART_PIN_NO_CHANGE));

    printf("gps device: GPS on UART2 (rx %d, tx %d), 1-Wire slave on GPIO%d\n", GPS_RX_PIN, GPS_TX_PIN, OW_PIN);

    uint8_t buf[128];
    int64_t last_status = 0;
    int64_t last_publish = 0;
    uint32_t nmea_bytes = 0;

    for (;;) {
        int n = uart_read_bytes(GPS_UART, buf, sizeof(buf), pdMS_TO_TICKS(100));

        for (int i = 0; i < n; i++) {
            gps.encode((char)buf[i]);
        }
        if (n > 0) {
            nmea_bytes += n;
#if ECHO_NMEA
            fwrite(buf, 1, n, stdout);
#endif
        }

        int64_t now = esp_timer_get_time() / 1000;

        // new position -> publish now, else once a second so the fix ages out
        if (gps.location.isUpdated() || now - last_publish >= 1000) {
            publish_fix();
            last_publish = now;
        }

        // core 1 served a node
        static uint32_t seen_reads, seen_resets;
        uint32_t reads = ow_reads, resets = ow_resets;

        if (reads != seen_reads) {
            const gps_ow_frame_t &f = frames[__atomic_load_n(&frame_idx, __ATOMIC_ACQUIRE)];
            const uint8_t *b = (const uint8_t *)&f;
            char hex[3 * sizeof(f) + 1];

            for (size_t i = 0; i < sizeof(f); i++) {
                snprintf(&hex[3 * i], 4, "%02X ", b[i]);
            }
            printf("[1-Wire] node: reset+presence x%lu, MATCH_ROM A7 47 50 53 00 00 01 A0 ok, READ_FIX 0xB5 -> "
                   "sent %u B: %s(%s)\n",
                   (unsigned long)(resets - seen_resets), (unsigned)sizeof(f), hex,
                   (f.flags & GPS_OW_FLAG_FIX) ? "FIX" : "no fix");
            seen_reads = reads;
            seen_resets = resets;
        }

        if (now - last_status >= STATUS_PERIOD_MS) {
            const gps_ow_frame_t &f = frames[__atomic_load_n(&frame_idx, __ATOMIC_ACQUIRE)];
            printf("[status] nmea=%luB sats=%lu hdop=%.1f fix=%s lat=%.7f lon=%.7f alt=%dm | 1-Wire resets=%lu "
                   "matches=%lu reads=%lu dq=%s\n",
                   (unsigned long)nmea_bytes, (unsigned long)gps.satellites.value(), gps.hdop.hdop(),
                   (f.flags & GPS_OW_FLAG_FIX) ? "YES" : "no", f.loc.lat / 1e7, f.loc.lon / 1e7, f.loc.alt,
                   (unsigned long)ow_resets, (unsigned long)ow_matches, (unsigned long)ow_reads,
                   gpio_get_level((gpio_num_t)OW_PIN) ? "high" : "LOW (stuck/shorted?)");
            last_status = now;
        }
    }
}

/** @brief starts the 1-Wire slave (core 1) & the GPS reader (core 0) */
extern "C" void app_main(void)
{
    publish_fix(); // "no fix" frame b4 the first NMEA sentence
    xTaskCreatePinnedToCore(onewire_slave_task, "ow_slave", 4096, NULL, configMAX_PRIORITIES - 1, NULL, 1);
    xTaskCreatePinnedToCore(gps_task, "gps", 4096, NULL, 5, NULL, 0);
}
