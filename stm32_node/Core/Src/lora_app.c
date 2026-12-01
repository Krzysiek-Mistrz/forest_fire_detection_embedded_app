/* simple transmit-receive application 4 an STM32 node */

#include "lora_app.h"
#include <stdarg.h>
#include <stdio.h>
#include "LoRa_port_stm32.h"
#include "LoRa_waveshare.h"
#include "cmsis_os.h"
#include "spi.h"
#include "usart.h"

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
static lora_packet_t packet;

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
    uint32_t counter = 0;
    uint32_t last_tx = HAL_GetTick() - BEACON_PERIOD_MS;

    for (;;) {
        status = lora_receive(&radio, &packet, 20);

        if (status == LORA_OK) {
            const uint8_t *data = packet.data;
            size_t data_len = packet.len;
            lora_waveshare_parse(&packet, &data, &data_len);
            while (data_len > 0 && (data[data_len - 1] == '\r' || data[data_len - 1] == '\n')) {
                data_len--;
            }
            log_printf("RX %u B rssi=%d snr=%d: %.*s\r\n",
                       (unsigned)data_len, packet.rssi_dbm, packet.snr_db,
                       (int)data_len, (const char *)data);
        } else if (status != LORA_ERR_TIMEOUT) {
            log_printf("RX error %d\r\n", status);
        }

        if (HAL_GetTick() - last_tx >= BEACON_PERIOD_MS) {
            last_tx = HAL_GetTick();
            char msg[48];
            int len = snprintf(msg, sizeof(msg), NODE_NAME " #%lu up=%lus\r\n",
                               (unsigned long)counter++,
                               (unsigned long)(last_tx / 1000U));
            status = lora_waveshare_send(&radio, msg, (size_t)len);
            log_printf("TX %s (%d): %s", status == LORA_OK ? "ok" : "FAIL", status, msg);
        }
    }
}
