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

#define NODE_NAME        "stm32"
#define BEACON_PERIOD_MS 2000U
#define LOG log_printf // mesh logs go over UART2 2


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

static void log_printf(const char *fmt, ...)
{
    static char line[320];
    va_list args;
    va_start(args, fmt);
    // vsnprintf returns the number of characters that would have been written if enough space had been available
    int n = vsnprintf(line, sizeof(line), fmt, args);
    va_end(args);

    if (n > 0) {
        if (n >= (int)sizeof(line)) {
            n = sizeof(line) - 1;
        }

        HAL_UART_Transmit(&huart2, (uint8_t *)line, (uint16_t)n, 100);
    }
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
asadsda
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
            msg.payload.battery = 0; //get_battery
            msg.payload.temp = 0; //get_temp
            msg.payload.humidity = 0; //get_humidity
            msg.payload.fire = 0; //get_fire
            msg.payload.smoke = 0; //get_smoke
            status = mesh_send(&radio, PC_NODE_ID, msg);
            log_printf("TX %s (%d): %s", status == LORA_OK ? "ok" : "FAIL", status, msg);
        }
    }
}
