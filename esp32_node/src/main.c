/* Simple transmit-receive application for an ESP32 node (beacon every 2 s + reception). */

#include <stdio.h>
#include "LoRa_port_esp32.h"
#include "LoRa_waveshare.h"
#include "lora_callback.h"
#include "esp_random.h"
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

// @brief called by the mesh when a msg addressed 2 this node arrives
static void on_mesh_rx(node_id_t src, const uint8_t *payload, size_t len)
{
    while (len > 0 && (payload[len - 1] == '\r' || payload[len - 1] == '\n')) {
        len--;
    }

    ESP_LOGI(TAG, "RX from 0x%04X (%u B): %.*s", src, (unsigned)len, (int)len, (const char *)payload);
}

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
    mesh_init(esp_random());
    mesh_set_rx_callback(on_mesh_rx);
    uint32_t counter = 0;
    uint32_t last_tx = millis() - BEACON_PERIOD_MS;

    for (;;) {
        lora_callback(&radio); // receives & handles mesh traffic (forward, dedup, rx callback)

        if (millis() - last_tx >= BEACON_PERIOD_MS) {
            measurement_msg_t msg;
            msg.payload.battery = 1; //get_battery
            msg.payload.temp = 2; //get_temp
            msg.payload.humidity = 3; //get_humidity
            msg.payload.fire = 4; //get_fire
            msg.payload.smoke = 5; //get_smoke
            status = mesh_send(&radio, (mesh_msg_t*)&msg, MEASUREMENTS, sizeof(msg.payload));
            ESP_LOGI(TAG, "TX %s (%d) #%lu", status == LORA_OK ? "ok" : "FAIL", status,
                     (unsigned long)(counter - 1));
        }
    }
}
