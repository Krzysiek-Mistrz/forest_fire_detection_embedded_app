#pragma once

#include <stdint.h>


typedef uint16_t node_id_t;
typedef uint8_t ttl_t;
typedef uint16_t seq_t;

typedef enum {
    MEASUREMENTS,
    LOCALIZATION
} msg_type_t;

// @brief data from fotorezistor
typedef struct __attribute__((packed)) {
    uint16_t battery;
    uint16_t temp;
    uint16_t humidity;
    uint8_t fire;
    uint8_t smoke;
} localization_t;

// @brief create this message at the start of interrupt lifecycle - store all data to it -> send
typedef struct __attribute__((packed)) {
    uint16_t battery;
    uint16_t temp;
    uint16_t humidity;
    uint8_t fire;
    uint8_t smoke;
} measurement_t;

// @brief mesh header, sits at the start of every payload -> after the waveshare header
typedef struct __attribute__((packed)){
    node_id_t src; // source node ID
    node_id_t dst; // destination node ID
    seq_t seq; // sequence number
    ttl_t TTL; // time to live
    uint8_t msg_id;
} mesh_header_t;

// @brief mesh message = header + payload
typedef struct __attribute__((packed)) {
    mesh_header_t header;
    uint8_t payload[];
} mesh_msg_t;

// @brief mesh message = header + payload
typedef struct __attribute__((packed)) {
    mesh_header_t header;
    localization_t payload;
} localization_msg_t;

// @brief mesh message = header + payload
typedef struct __attribute__((packed)) {
    mesh_header_t header;
    measurement_t payload;
} measurement_msg_t;