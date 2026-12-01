/* Simple transmit-receive application for an ESP32 node (beacon every 2 s + reception). */

#include <stdio.h>
#include "LoRa_port_esp32.h"
#include "LoRa_waveshare.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#define NODE_NAME        "esp32"
#define BEACON_PERIOD_MS 2000U


static const char *TAG = "lora";
static lora_esp32_t radio_hw = {
    .host      = SPI2_HOST,
    .sck_pin   = 12,
    .miso_pin  = 13,
    .mosi_pin  = 11,
    .nss_pin   = 10,
    .reset_pin = 9,
};
static lora_t radio;
static lora_packet_t packet;

static uint32_t millis(void)
{
    return (uint32_t)(esp_timer_get_time() / 1000);
}

void app_main(void)
{
    lora_port_t port;
    ESP_ERROR_CHECK(lora_esp32_open(&radio_hw, &port));
    lora_status_t status;

    while ((status = lora_init(&radio, &port, NULL)) != LORA_OK) {
        ESP_LOGE(TAG, "LoRa init error %d - check conn - retry...", status);
        vTaskDelay(pdMS_TO_TICKS(1000));
    }

    ESP_LOGI(TAG, "LoRa init OK (" NODE_NAME ")");

    uint32_t counter = 0;
    uint32_t last_tx = millis() - BEACON_PERIOD_MS;

    for (;;) {
        status = lora_receive(&radio, &packet, 20);

        if (status == LORA_OK) {
            const uint8_t *data = packet.data;
            size_t data_len = packet.len;
            lora_waveshare_parse(&packet, &data, &data_len);

            while (data_len > 0 && (data[data_len - 1] == '\r' || data[data_len - 1] == '\n')) {
                data_len--;
            }

            ESP_LOGI(TAG, "RX %u B rssi=%d snr=%d: %.*s", (unsigned)data_len,
                     packet.rssi_dbm, packet.snr_db, (int)data_len, (const char *)data);
        } else if (status != LORA_ERR_TIMEOUT) {
            ESP_LOGW(TAG, "RX error %d", status);
        }

        if (millis() - last_tx >= BEACON_PERIOD_MS) {
            last_tx = millis();
            char msg[48];
            int len = snprintf(msg, sizeof(msg), NODE_NAME " #%lu up=%lus\r\n",
                               (unsigned long)counter++, (unsigned long)(last_tx / 1000U));
            status = lora_waveshare_send(&radio, msg, (size_t)len);
            ESP_LOGI(TAG, "TX %s (%d) #%lu", status == LORA_OK ? "ok" : "FAIL", status,
                     (unsigned long)(counter - 1));
        }
    }
}
