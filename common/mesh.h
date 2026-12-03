#include <stdint.h>
#include <stdlib.h>
#include <stdio.h>
#include <stdbool.h>
#include "LoRa_waveshare.h"
#include "LoRa.h"
#include "logger.h"


#define PC_NODE_ID 0xFFFF
#define OWN_ID 0x0001 //TODO: unique and platform independent
#define MAX_TTL 0xFF

typedef uint16_t node_id_t;
typedef uint8_t ttl_t;
typedef uint16_t seq_t;

typedef struct __attribute__((packed)){
    node_id_t src;
    node_id_t dst;
    seq_t seq;
    ttl_t TTL;
} mesh_header_t;

typedef struct __attribute__((packed)) {
    mesh_header_t header;
    uint8_t payload[];
} mesh_msg_t;

typedef enum {
    MESH_OK,
    MESH_SKIP,
    MESH_ERR,
} mesh_status_t;


static seq_t seq = 0;
static mesh_header_t mesh_header_cache[256];
static uint8_t mesh_header_cache_index = 0;

lora_status_t mesh_send(lora_t *lora, mesh_msg_t* msg, size_t msg_size){

    return lora_waveshare_send(lora, msg, msg_size);
}


mesh_msg_t* alloc_mesh_msg(size_t payload_len, size_t* msg_size) {
    if (msg_size == NULL) return NULL;
    *msg_size = sizeof(mesh_header_t) + payload_len;
    if (*msg_size > LORA_WAVESHARE_MAX_PAYLOAD) {
        LOG("Error: Message size exceeds maximum payload size.\n");
        return NULL;
    }

    mesh_msg_t* msg = (mesh_msg_t*)malloc(*msg_size);

    if (msg == NULL) {
        LOG("Error: Failed to allocate memory for message.\n");
        return NULL;
    }

    msg->header = (mesh_header_t){
        .src = OWN_ID,
        .dst = PC_NODE_ID,
        .seq = seq++,
        .TTL = MAX_TTL
    };

    return msg;
}

bool forward_mesh_msg(lora_t *lora, mesh_msg_t* msg, size_t msg_size) {
    lora_status_t status = mesh_send(lora, msg, msg_size);
    return status == LORA_OK;
}

mesh_status_t mesh_receive(lora_t *lora, void *raw_data, size_t data_len){
    mesh_msg_t *mesh_msg = (mesh_msg_t *)raw_data;

    if (mesh_msg->header.src == OWN_ID) {
        return MESH_SKIP;
    }

    for (uint16_t i = 0; i < 256; i++) {
        if (mesh_header_cache[i].src == mesh_msg->header.src &&
            mesh_header_cache[i].seq == mesh_msg->header.seq &&
            mesh_header_cache[i].dst == mesh_msg->header.dst) {
            return MESH_SKIP;
        }
    }

    mesh_header_cache[mesh_header_cache_index++] = mesh_msg->header;

    if (mesh_msg->header.dst == OWN_ID) {
        return MESH_OK;
    }

    if (mesh_msg->header.TTL-- <= 1) {
        return MESH_SKIP;
    }


    return forward_mesh_msg(lora, mesh_msg, data_len) ? MESH_SKIP : MESH_ERR;    
}
