#include "mesh.h"


bool lora_callback(lora_t *lora) {
    lora_packet_t packet;


    lora_status_t status = lora_receive(lora, &packet, LORA_MAX_PAYLOAD);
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