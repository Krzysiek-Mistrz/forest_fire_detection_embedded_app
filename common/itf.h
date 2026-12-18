/**
 * @file itf.h
 * @brief common interface for the ESP32 node & the PC dongle, mesh header, msg types & payloads
 */

#pragma once

#include <stdint.h>
#include "mesh.h"

// mesh header, node_id_t & co come from MeshLib, the frame is | src | dst | seq | ttl | msg_id | payload |
// dst 0xFFFF is the broadcast, every node that hears it forwards it, so it reaches the PC dongle too
#define PC_NODE_ID MESH_ADDR_BROADCAST

/** @brief msg_id in the mesh header */
typedef enum {
    MEASUREMENTS,
    LOCALIZATION
} msg_type_t;

/** @brief node position 4m the GPS device, see gps_onewire.h */
typedef struct __attribute__((packed)) {
    int32_t lat;  // 1e-7 deg, 522297000 = 52.2297000 N, south < 0
    int32_t lon;  // 1e-7 deg, west < 0
    int16_t alt;  // m above sea level
    uint8_t sats; // sats used in the fix
    uint8_t hdop; // 0.1 units (10 = 1.0), 255 = 25.5 or worse
} localization_t;

/** @brief MEASUREMENTS payload, conversions in measurement.h */
typedef struct __attribute__((packed)) {
    uint16_t battery;  // pack mV
    int16_t temp;      // 0.1 degC, signed (forest freezes), INT16_MIN = sensor error
    uint16_t humidity; // MEAS_HUMIDITY_NONE, no sensor yet
    uint8_t fire;      // bit i = flame sensor i sees flame
    uint8_t smoke;     // MQ-2 A0 in 20 mV steps, 0xFF = sensor error
    uint8_t sound;     // loudest mic frame (100 Hz..5 kHz) in dB re 1 mV RMS + 40, 0xFF = mic error
    uint8_t shots;     // gunshots since the last measurement, saturates at 254
    uint8_t saw;       // s of chainsaw since the last measurement, saturates at 254
} measurement_t;

/** @brief mesh msg w/ a LOCALIZATION payload */
typedef struct __attribute__((packed)) {
    mesh_header_t header;
    localization_t payload;
} localization_msg_t;

/** @brief mesh msg w/ a MEASUREMENTS payload */
typedef struct __attribute__((packed)) {
    mesh_header_t header;
    measurement_t payload;
} measurement_msg_t;
