/**
 * @file gps_onewire_read.h
 * @brief node side of gps_onewire.h, asks the GPS device on the DS18B20 bus 4 its fix
 * @note needs the raw bus functions of the DS18B20 driver, so only nodes include it
 */
#pragma once

#include <stdbool.h>
#include <string.h>
#include "gps_onewire.h"
#include "temp_ds18b20.h"

/** @brief result of gps_ow_read() */
typedef enum {
    GPS_OW_OK = 0, // *out filled w/ a valid fix
    GPS_OW_NO_FIX, // device answered, no fix yet
    GPS_OW_ABSENT, // nobody answered or garbage
} gps_ow_status_t;

/**
 * @brief one transaction: reset, MATCH_ROM, READ_FIX, 14 B frame, CRC check
 * @param port DS18B20 bus access
 * @param out position, valid only on GPS_OW_OK
 * @return see gps_ow_status_t
 * @note ~25 ms on the STM32 USART port, ~9 ms on the ESP32 bit-bang one
 */
static inline gps_ow_status_t gps_ow_read(const ds18b20_port_t *port, localization_t *out)
{
    static const uint8_t match = DS18B20_CMD_MATCH_ROM;
    static const uint8_t rom[8] = GPS_OW_ROM_INIT;
    static const uint8_t read_fix = GPS_OW_CMD_READ_FIX;
    gps_ow_frame_t frame;
    uint8_t *raw = (uint8_t *)&frame;

    if (ds18b20_bus_reset(port) != DS18B20_OK ||
        ds18b20_bus_write(port, &match, 1) != DS18B20_OK ||
        ds18b20_bus_write(port, rom, sizeof(rom)) != DS18B20_OK ||
        ds18b20_bus_write(port, &read_fix, 1) != DS18B20_OK ||
        ds18b20_bus_read(port, raw, sizeof(frame)) != DS18B20_OK) {
        return GPS_OW_ABSENT;
    }

    bool all_ff = true; // nobody driving the line

    for (size_t i = 0; i < sizeof(frame); i++) {
        all_ff = all_ff && raw[i] == 0xFF;
    }

    if (all_ff || ds18b20_crc8(raw, sizeof(frame) - 1) != frame.crc) {
        return GPS_OW_ABSENT;
    }

    if (!(frame.flags & GPS_OW_FLAG_FIX)) {
        return GPS_OW_NO_FIX;
    }

    memcpy(out, &frame.loc, sizeof(*out));

    return GPS_OW_OK;
}
