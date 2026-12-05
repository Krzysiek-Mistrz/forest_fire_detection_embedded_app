#pragma once

#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <stdbool.h>
#include "LoRa_waveshare.h"
#include "LoRa.h"
#include "logger.h"
#include "itf.h"

#define PC_NODE_ID 0xFFFF

// unique ID of this node, !!!MUST!!! be set per node by the build, eg. -DOWN_ID=0x0002
#ifndef OWN_ID
#error "OWN_ID not defined, add -DOWN_ID=<unique id> to the compile definitions of this node"
#endif

//  ttl is in simple words the number of times a message can be forwarded by other nodes before it is discarded
#define MAX_TTL 5 // max hops, flooding w/ big TTL only clogs the band tyoe shi...
#define MESH_LBT_TRIES      4 // how many times we check the channel b4 sending anyway
#define MESH_BACKOFF_MIN_MS 20 // random backoff range when the channel is busy
#define MESH_BACKOFF_MAX_MS 200
#define MESH_FWD_JITTER_MAX_MS 100 // random delay b4 forwarding so neighbours dont all talk at once


<<<<<<< Updated upstream
=======
typedef uint16_t node_id_t;
typedef uint8_t ttl_t;
typedef uint16_t seq_t;

// @brief mesh header, sits at the start of every payload -> after the waveshare header
typedef struct __attribute__((packed)){
    node_id_t src; // source node ID
    node_id_t dst; // destination node ID
    seq_t seq; // sequence number which in simple words is a counter that increments 4 every message...
    ttl_t TTL; // time to live
} mesh_header_t;

// @brief mesh message = header + payload
typedef struct __attribute__((packed)) {
    mesh_header_t header; // mesh header
    uint8_t payload[]; // array mem 4 payload
} mesh_msg_t;
>>>>>>> Stashed changes

// @brief status codes 4 mesh ops
typedef enum {
    MESH_OK,   // msg 4 us, delivered 2 the app
    MESH_SKIP, // nothing 2 do (dup, own msg, ttl ended or forwarded)
    MESH_ERR,  // forwarding failed
} mesh_status_t;

// @brief called when a msg addressed 2 this node arrives, payload points into the rx buffer so copy it if need later type shi...
typedef void (*mesh_rx_cb_t)(node_id_t src, const uint8_t *payload, size_t len);

static seq_t seq = 0;
static mesh_header_t mesh_header_cache[256];
static uint8_t mesh_header_cache_index = 0;
static uint32_t mesh_rng_state = 1;
static mesh_rx_cb_t mesh_rx_cb = NULL;
static uint8_t mesh_tx_buf[LORA_WAVESHARE_MAX_PAYLOAD]; // static tx buffer instead of malloc, heap is tiny and malloc could fail in the middle of a send...

// @brief xorshift32 random number, good enough 4 backoff
static inline uint32_t mesh_random(void) {
    // it works like this: https://en.wikipedia.org/wiki/Xorshift#xorshift* :)
    mesh_rng_state ^= mesh_rng_state << 13;
    mesh_rng_state ^= mesh_rng_state >> 17;
    mesh_rng_state ^= mesh_rng_state << 5;

    return mesh_rng_state;
}

// @brief random value in [min, max]
static inline uint32_t mesh_random_range(uint32_t min, uint32_t max) {
    return min + mesh_random() % (max - min + 1);
}

// @brief inits mesh, seed should differ on every boot -> eg. esp_random() || UID ^ tick so seq doesnt restart from the same
// value after reboot, otherwise others drop our msgs as duplicates until their cache rolls over
static inline void mesh_init(uint32_t seed) {
    mesh_rng_state = (seed ^ ((uint32_t)OWN_ID * 2654435761UL)) | 1; // never 0 or xorshift is stuck
    seq = (seq_t)mesh_random();
    mesh_header_cache_index = 0;
}

// @brief sets the func called when a msg 4 this node arrives
static inline void mesh_set_rx_callback(mesh_rx_cb_t cb) {
    mesh_rx_cb = cb;
}

// @brief fills static tx buffer w/ header dst = PC, payload is written by the caller. returns NULL if too big
// buffer is valid until the next call, no free() needed
void fill_header(measurement_msg_t* msg) {
    msg->header.src = OWN_ID;
    msg->header.dst = PC_NODE_ID;
    msg->header.seq = seq++;
    msg->header.TTL = MAX_TTL;
    msg->header.msg_id = MEASUREMENTS;
}

// @brief listen-before-talk, checks the channel & if its busy waits random time & tries again
// after MESH_LBT_TRIES we send anyway, better risk a collision than drop an alarm
static inline lora_status_t mesh_send(lora_t *lora, measurement_msg_t* msg){
    fill_header(msg);
    for (int i = 0; i < MESH_LBT_TRIES; i++) {
        bool busy = false;
        lora_status_t status = lora_channel_busy(lora, &busy);

        if (status != LORA_OK && status != LORA_ERR_TIMEOUT) {
            return status; // SPI is dead, no point in trying
        }
        if (status == LORA_OK && !busy) {
            break;
        }

        lora->port.delay_ms(lora->port.ctx, mesh_random_range(MESH_BACKOFF_MIN_MS, MESH_BACKOFF_MAX_MS) * (i + 1));
    }

    return lora_waveshare_send(lora, msg, sizeof(measurement_msg_t));
}

// @brief forwards msg after a random delay, so all the neighbours that heard it dont rebroadcast at the same moment
static inline bool forward_mesh_msg(lora_t *lora, measurement_msg_t* msg, size_t msg_size) {
    lora->port.delay_ms(lora->port.ctx, mesh_random_range(1, MESH_FWD_JITTER_MAX_MS));
    lora_status_t status = mesh_send(lora, msg);

    return status == LORA_OK;
}

// @brief handles msg received 4m the radio-> skips own & duplicate msgs, delivers msgs 4 us 2 the rx callback
// & forwards the rest flooding till TTL ends
static inline mesh_status_t mesh_receive(lora_t *lora, void *raw_data, size_t data_len){
    measurement_msg_t *mesh_msg = (measurement_msg_t *)raw_data;

    if (data_len < sizeof(mesh_header_t)) {
        return MESH_SKIP;
    }

    // skip msgs that we sent ourselves, they r duplicates of what we already forwarded
    if (mesh_msg->header.src == OWN_ID) {
        return MESH_SKIP;
    }

<<<<<<< Updated upstream
    for (uint16_t i = 0; i < 256; i++) {
=======
    // skip msgs which r alreadyt in our cache
    for (uint16_t i = 0; i < mesh_header_cache_count; i++) {
>>>>>>> Stashed changes
        if (mesh_header_cache[i].src == mesh_msg->header.src &&
            mesh_header_cache[i].seq == mesh_msg->header.seq &&
            mesh_header_cache[i].dst == mesh_msg->header.dst) {
            return MESH_SKIP;
        }
    }

    mesh_header_cache[mesh_header_cache_index++] = mesh_msg->header;

<<<<<<< Updated upstream
=======
    if (mesh_header_cache_count < 256) {
        mesh_header_cache_count++;
    }

    // if the msg is 4 us, call the callback & dont forward it
>>>>>>> Stashed changes
    if (mesh_msg->header.dst == OWN_ID) {
        if (mesh_rx_cb != NULL) {
            mesh_rx_cb(mesh_msg->header.src, (const uint8_t *)&mesh_msg->payload, data_len - sizeof(mesh_header_t));
        }

        return MESH_OK;
    }

    // decrement ttl so that packets dont flood the network...
    if (mesh_msg->header.TTL-- <= 1) {
        return MESH_SKIP;
    }

    return forward_mesh_msg(lora, mesh_msg, data_len) ? MESH_SKIP : MESH_ERR;
}
