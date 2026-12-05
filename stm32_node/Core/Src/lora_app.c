/* simple transmit-receive application 4 an STM32 node */

#include "lora_app.h"
#include <stdarg.h>
#include <stdio.h>
#include "LoRa_port_stm32.h"
#include "LoRa_waveshare.h"
#include "cmsis_os.h"
#include "spi.h"
#include "usart.h"
#include "lora_callback.h"
#include "itf.h"
#include "logger.h"

#define NODE_NAME        "stm32"
#define BEACON_PERIOD_MS 2000U


static lora_stm32_t radio_hw = {
    .hspi       = &hspi1,
    .cs_port    = GPIOA,
    .cs_pin     = GPIO_PIN_4,
    .reset_port = GPIOA,
    .reset_pin  = GPIO_PIN_5,
};
static lora_t radio;

void lora_stm32_delay_ms(uint32_t ms) // override __weak...
{
    osDelay(ms);
}

// @brief called by the mesh when a msg addressed 2 this node arrives
static void on_mesh_rx(node_id_t src, const uint8_t *payload, size_t len)
{
    while (len > 0 && (payload[len - 1] == '\r' || payload[len - 1] == '\n')) {
        len--;
    }
    
    log_printf("RX from 0x%04X (%u B): %.*s\r\n", src, (unsigned)len, (int)len, (const char *)payload);
}

void LoraAppTask(void *argument)
{
    (void)argument;
    lora_port_t port = lora_stm32_port(&radio_hw);
    lora_status_t status;

    while ((status = lora_init(&radio, &port, NULL)) != LORA_OK) {
        log_printf("LoRa init error %d - sprawdz polaczenia, ponawiam\r\n", status);
        osDelay(1000);
    }

    log_printf("LoRa init OK (" NODE_NAME ")\r\n");
    mesh_init(HAL_GetUIDw0() ^ HAL_GetTick() ^ SysTick->VAL);
    mesh_set_rx_callback(on_mesh_rx);
    uint32_t counter = 0;
    uint32_t last_tx = HAL_GetTick() - BEACON_PERIOD_MS;

    for (;;) {
        lora_callback(&radio); // receives & handles mesh traffic (forward, dedup, rx callback)

        if (HAL_GetTick() - last_tx >= BEACON_PERIOD_MS) {
            last_tx = HAL_GetTick();
            //intended way to fill msg
            measurement_msg_t msg;
            msg.payload.battery = 1; //get_battery
            msg.payload.temp = 2; //get_temp
            msg.payload.humidity = 3; //get_humidity
            msg.payload.fire = 4; //get_fire
            msg.payload.smoke = 5; //get_smoke
            status = mesh_send(&radio, (mesh_msg_t*)&msg, MEASUREMENTS, sizeof(msg.payload));
            log_printf("TX %s (%d)\r\n", status == LORA_OK ? "ok" : "FAIL", status);
        }
    }
}
