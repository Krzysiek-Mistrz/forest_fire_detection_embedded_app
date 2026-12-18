/**
 * @file gps_onewire.h
 * @brief 1-Wire protocol between a node (master) & the GPS device (emulated slave)
 *
 * The GPS device sits on the same DQ line as the node's DS18B20 (GND + DQ, no VCC). It ignores READ_ROM,
 * SKIP_ROM, SEARCH_ROM & all DS18B20 commands, so the thermometer works as if it was alone. It answers only
 * after MATCH_ROM w/ its own ROM:
 *
 *   reset -> presence
 *   master writes 0x55, GPS_OW_ROM (8 B), GPS_OW_CMD_READ_FIX
 *   master reads gps_ow_frame_t (14 B, last byte = Dallas CRC-8 of the 13 b4 it)
 */
#pragma once

#include <stdint.h>
#include "itf.h"

// family 0xA7 (not a real Maxim one), "GPS", serial 1, CRC-8
#define GPS_OW_ROM_INIT     { 0xA7, 'G', 'P', 'S', 0x00, 0x00, 0x01, 0xA0 }
#define GPS_OW_CMD_READ_FIX 0xB5
#define GPS_OW_FLAG_FIX     0x01 // localization is valid

/** @brief reply 2 GPS_OW_CMD_READ_FIX */
typedef struct __attribute__((packed)) {
    uint8_t flags;      // GPS_OW_FLAG_*
    localization_t loc; // same units as the LoRa LOCALIZATION payload
    uint8_t crc;        // Dallas CRC-8 (x^8 + x^5 + x^4 + 1) of all bytes b4 it
} gps_ow_frame_t;

#ifdef __cplusplus
static_assert(sizeof(gps_ow_frame_t) == 14, "gps_ow_frame_t is part of the 1-Wire protocol");
#else
_Static_assert(sizeof(gps_ow_frame_t) == 14, "gps_ow_frame_t is part of the 1-Wire protocol");
#endif
