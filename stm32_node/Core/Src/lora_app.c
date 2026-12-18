/**
 * @file lora_app.c
 * @brief STM32 node radio task: mesh rx & forwarding, sends what the sensor task produces
 */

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
#include "sensors_app.h"

#define NODE_NAME "stm32"

static lora_stm32_t radio_hw = {
    .hspi       = &hspi1,
    .cs_port    = GPIOA,
    .cs_pin     = GPIO_PIN_4,
    .reset_port = GPIOA,
    .reset_pin  = GPIO_PIN_5,
};
static lora_t radio;
static mesh_t mesh;

void lora_stm32_delay_ms(uint32_t ms) // overrides the weak one
{
    osDelay(ms);
}

/**
 * @brief mesh seed 4m the L412 hardware RNG, so seq differs after every reset
 * @return seed
 * @note UID ^ tick ^ SysTick alone is the same on every boot -> same seq after a restart & the PC & other nodes
 * drop our msgs as duplicates. Registers directly, no CubeMX / HAL RNG needed
 */
static uint32_t hw_random_seed(void)
{
    uint32_t seed = HAL_GetUIDw0() ^ HAL_GetUIDw1() ^ HAL_GetUIDw2() ^ HAL_GetTick() ^ SysTick->VAL;

    RCC->CRRCR |= RCC_CRRCR_HSI48ON; // RNG runs on CLK48, CLK48SEL = 00 -> HSI48

    for (uint32_t t0 = HAL_GetTick(); !(RCC->CRRCR & RCC_CRRCR_HSI48RDY);) {
        if (HAL_GetTick() - t0 > 10) {
            RCC->CRRCR &= ~RCC_CRRCR_HSI48ON;

            return seed; // no HSI48 -> weak seed, better than nothing
        }
    }

    RCC->CCIPR &= ~RCC_CCIPR_CLK48SEL;
    RCC->AHB2ENR |= RCC_AHB2ENR_RNGEN;
    (void)RCC->AHB2ENR; // read back, the clock must be on b4 we touch RNG
    RNG->CR |= RNG_CR_RNGEN;

    for (uint32_t t0 = HAL_GetTick(); HAL_GetTick() - t0 <= 10;) {
        if (RNG->SR & (RNG_SR_CECS | RNG_SR_SECS)) {
            break; // clock or seed error -> keep the weak seed
        }
        if (RNG->SR & RNG_SR_DRDY) {
            seed ^= RNG->DR;
            break;
        }
    }

    // RNG & HSI48 off again, they only eat power
    RNG->CR &= ~RNG_CR_RNGEN;
    RCC->AHB2ENR &= ~RCC_AHB2ENR_RNGEN;
    RCC->CRRCR &= ~RCC_CRRCR_HSI48ON;

    return seed;
}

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

    char hex[3 * 16 + 1];
    size_t n = (len > 16) ? 16 : len;

    for (size_t i = 0; i < n; i++) {
        // convert each byte to a hex string, we convert bytes from payload to hex representation and store them in the hex array
        snprintf(&hex[3 * i], 4, "%02X ", payload[i]);
    }
    hex[3 * n] = '\0';

    log_printf("RX from 0x%04X (%u B): %s%s\r\n", header->src, (unsigned)len, hex, (len > n) ? "..." : "");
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
    uint32_t seed = hw_random_seed();
    mesh_config_t cfg = {0};
    // the glue fills tx, delay & channel check of the radio, we add the rx callback
    portalora_glue_config(&cfg, &radio, OWN_ID);
    cfg.on_rx = on_mesh_rx;

    if (mesh_init(&mesh, &cfg, seed) != MESH_OK) {
        log_printf("mesh init error\r\n");
    }

    log_printf("mesh seed 0x%08lX\r\n", (unsigned long)seed);

    for (;;) {
        lora_callback(&mesh, &radio);
        lora_watchdog(&radio);
        measurement_t meas;

        if (sensors_get_measurement(&meas)) {
            mesh_status_t tx = mesh_send(&mesh, PC_NODE_ID, MEASUREMENTS, &meas, sizeof(meas));
            log_printf("TX meas t=%lus %s (%d)\r\n", (unsigned long)(osKernelGetTickCount() / 1000U),
                       tx == MESH_OK ? "ok" : "FAIL", tx);

            if (tx == MESH_ERR_TX) {
                lora_reinit(&radio, "TX failed"); // this msg is lost, the next one goes through a working radio
            }
        }

        localization_t loc;

        if (sensors_get_localization(&loc)) {
            mesh_status_t tx = mesh_send(&mesh, PC_NODE_ID, LOCALIZATION, &loc, sizeof(loc));
            log_printf("TX loc %s (%d)\r\n", tx == MESH_OK ? "ok" : "FAIL", tx);

            if (tx == MESH_ERR_TX) {
                lora_reinit(&radio, "TX failed");
            }
        }
    }
}
