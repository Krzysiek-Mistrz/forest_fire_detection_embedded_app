#pragma once

#include "mesh.h"

#define LORA_RX_TIMEOUT_MS 20 // how long we wait 4 a packet, it blocks the radio task...


// @brief polls radio once, parses waveshare & mesh headers & passes the msg 2 the mesh
// returns true only if a msg 4 this node was delivered
static inline bool lora_callback(lora_t *lora) {
    static lora_packet_t packet; // static, ~260 B is too much 4 small stack
    lora_status_t status = lora_receive(lora, &packet, LORA_RX_TIMEOUT_MS);

    if (status == LORA_ERR_TIMEOUT) {
        return false; // nothing came, type shit...
    }
    if (status != LORA_OK) {
        LOG("Error: Failed to receive LoRa packet. Status: %d\n", status);
        
        return false;
    }

    const uint8_t *raw_data = NULL;
    size_t data_len = 0;

    if (!lora_waveshare_parse(&packet, &raw_data, &data_len)) {
        LOG("Error: Failed to parse LoRa packet.\n");
        return false;
    }

    if (data_len < sizeof(mesh_header_t)) {
        LOG("Error: Received data is too short to contain a valid mesh header.\n");
        return false;
    }
    return mesh_receive(lora, (void *)raw_data, data_len) == MESH_OK;
}
