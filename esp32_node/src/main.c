/**
 * @file main.c
 * @brief ESP32 node: sends sensor data 2 the PC & forwards other nodes msgs through the mesh
 */
#include <stdio.h>
#include "LoRa_port_esp32.h"
#include "LoRa_waveshare.h"
#include "lora_callback.h"
#include "sensors.h"
#include "esp_random.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#define NODE_NAME "esp32"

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
static mesh_t mesh;

/**
 * @brief mesh callback 4 msgs addressed 2 this node, the payload is binary so it is logged as hex
 * @param ctx unused
 * @param header header of the msg
 * @param payload msg payload
 * @param len payload size
 */
static void on_mesh_rx(void *ctx, const mesh_header_t *header, const uint8_t *payload, size_t len)
{
    (void)ctx;

    // broadcasts r measurements 4 the PC, we only log what was sent 2 us
    if (header->dst == PC_NODE_ID) {
        return;
    }

    ESP_LOGI(TAG, "RX from 0x%04X (%u B)", header->src, (unsigned)len);
    ESP_LOG_BUFFER_HEX(TAG, payload, len);
}

/** @brief inits the radio, mesh & sensors, then loops: mesh rx & forwarding, tx of measurements & positions */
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
    mesh_config_t cfg = {0};

    // the glue fills tx, delay & channel check of the radio, we add the rx callback
    portalora_glue_config(&cfg, &radio, OWN_ID);
    cfg.on_rx = on_mesh_rx;

    if (mesh_init(&mesh, &cfg, esp_random()) != MESH_OK) {
        ESP_LOGE(TAG, "mesh init error");
    }

    sensors_start();

    for (;;) {
        lora_callback(&mesh, &radio);
        lora_watchdog(&radio);

        measurement_t meas;

        if (sensors_get_measurement(&meas)) {
            mesh_status_t tx = mesh_send(&mesh, PC_NODE_ID, MEASUREMENTS, &meas, sizeof(meas));
            ESP_LOGI(TAG, "TX meas %s (%d)", tx == MESH_OK ? "ok" : "FAIL", tx);

            if (tx == MESH_ERR_TX) {
                lora_reinit(&radio, "TX failed"); // this msg is lost, the next one goes through a working radio
            }
        }

        localization_t loc;

        if (sensors_get_localization(&loc)) {
            mesh_status_t tx = mesh_send(&mesh, PC_NODE_ID, LOCALIZATION, &loc, sizeof(loc));
            ESP_LOGI(TAG, "TX loc %s (%d)", tx == MESH_OK ? "ok" : "FAIL", tx);

            if (tx == MESH_ERR_TX) {
                lora_reinit(&radio, "TX failed");
            }
        }
    }
}
