/**
 * @file lora_callback.h
 * @brief radio loop helpers: rx polling, re-init & watchdog
 */
#pragma once

#include "portalora_glue.h"
#include "logger.h"

// unique per node, set by the build e.g. -DOWN_ID=0x0002
#ifndef OWN_ID
#error "OWN_ID not defined, add -DOWN_ID=<unique id> to the compile definitions of this node"
#endif

#define LORA_RX_TIMEOUT_MS 20   // blocks the radio task
#define LORA_WD_WINDOW_MS  1000 // watchdog checks the crc error count once per window
#define LORA_WD_CRC_BURST  100  // more crc errs per window than real packets give, ~40/s at SF7, -> radio is dead

/**
 * @brief polls the radio once, the glue hands a received frame 2 the mesh
 * @param mesh mesh node state
 * @param lora radio handle
 * @return true only if a msg 4 this node was delivered
 */
static inline bool lora_callback(mesh_t *mesh, lora_t *lora) {
    // just poll the radio & hand a received frame 2 the mesh, forwarding etc. happen inside
    mesh_status_t status = portalora_glue_poll(mesh, lora, LORA_RX_TIMEOUT_MS);

    if (status == MESH_ERR_RX) {
        LOG("Error: Failed to receive LoRa packet.\r\n");
    }
    if (status == MESH_ERR_TX) {
        LOG("Error: Failed to forward a mesh msg.\r\n");
    }

    return status == MESH_DELIVERED;
}

/**
 * @brief inits the radio again w/ the same port & config
 * @param lora radio handle
 * @param why reason, only logged
 * @return lora_init() status
 */
static inline lora_status_t lora_reinit(lora_t *lora, const char *why) {
    // lora_init memsets *lora, so port & cfg must be copies
    lora_port_t port = lora->port;
    lora_config_t cfg = lora->cfg;
    lora_status_t status = lora_init(lora, &port, &cfg);
    LOG("radio %s -> re-init %s (%d)\r\n", why, status == LORA_OK ? "ok" : "FAIL", status);

    return status;
}

/**
 * @brief radio watchdog, call it in the radio loop
 * @param lora radio handle
 * @note after a power glitch the SX1278 stops answering on SPI (every reg reads 0xFF) -> endless crc errors,
 * fake "channel busy" & fake "TX ok". A failed TX is handled by the caller w/ lora_reinit()
 */
static inline void lora_watchdog(lora_t *lora) {
    static uint32_t window_start = 0;
    static uint32_t window_crc = 0;
    uint32_t now = lora->port.millis(lora->port.ctx);

    if (now - window_start < LORA_WD_WINDOW_MS) {
        return;
    }

    window_start = now;

    if (lora->crc_errors - window_crc >= LORA_WD_CRC_BURST) {
        lora_reinit(lora, "flooded w/ crc errors");
    }

    window_crc = lora->crc_errors; // lora_init zeroes the counter, so read it after
}
