/**
 * @file    temp_ds18b20.c
 * @brief   DS18B20 driver - platform independent protocol layer.
 *
 * Talks to the hardware only through the ds18b20_port_* functions of the selected backend.
 * Public functions are documented in temp_ds18b20.h.
 */

#include "temp_ds18b20.h"

#include <string.h>

/* ---------------------------------------------------------------- byte level */

/**
 * @brief  Writes one byte, LSB first.
 * @param  hw    Opened bus.
 * @param  byte  Byte to send.
 * @return ::DS18B20_OK on success, otherwise the backend error.
 */
static ds18b20_status_t ow_write_byte(ds18b20_hw_t *hw, uint8_t byte)
{
    for (uint8_t i = 0; i < 8; i++) {
        ds18b20_status_t st = ds18b20_port_write_bit(hw, (byte >> i) & 0x01U);
        if (st != DS18B20_OK) {
            return st;
        }
    }
    return DS18B20_OK;
}

/**
 * @brief  Reads bytes, LSB first.
 * @param  hw    Opened bus.
 * @param  data  Output buffer.
 * @param  size  Number of bytes to read.
 * @return ::DS18B20_OK on success, otherwise the backend error.
 */
static ds18b20_status_t ow_read_bytes(ds18b20_hw_t *hw, uint8_t *data, size_t size)
{
    for (size_t i = 0; i < size; i++) {
        uint8_t byte = 0;
        for (uint8_t j = 0; j < 8; j++) {
            uint8_t bit = 0;
            ds18b20_status_t st = ds18b20_port_read_bit(hw, &bit);
            if (st != DS18B20_OK) {
                return st;
            }
            byte |= (uint8_t)(bit << j);
        }
        data[i] = byte;
    }
    return DS18B20_OK;
}

/**
 * @brief  Checks whether a buffer contains only zeros.
 * @param  data  Buffer.
 * @param  size  Buffer length.
 * @return true if every byte is 0.
 */
static bool all_zero(const uint8_t *data, size_t size)
{
    for (size_t i = 0; i < size; i++) {
        if (data[i] != 0) {
            return false;
        }
    }
    return true;
}

/**
 * @brief  Validates a block whose last byte is its CRC-8.
 * @note   The CRC of an all-zero block is 0, so a line stuck low would pass the CRC
 *         check; all-zero data is rejected too.
 * @param  data  Block including the trailing CRC byte.
 * @param  size  Block length including the CRC byte.
 * @return ::DS18B20_OK if valid, ::DS18B20_ERR_CRC otherwise.
 */
static ds18b20_status_t check_crc(const uint8_t *data, size_t size)
{
    if (all_zero(data, size) || ds18b20_crc8(data, size - 1) != data[size - 1]) {
        return DS18B20_ERR_CRC;
    }
    return DS18B20_OK;
}

/**
 * @brief  Resets the bus and addresses the sensor (MATCH_ROM with the stored ROM, or SKIP_ROM).
 * @param  dev  Sensor handle.
 * @return ::DS18B20_OK on success, otherwise an error code.
 */
static ds18b20_status_t select_device(ds18b20_t *dev)
{
    ds18b20_status_t st = ds18b20_port_reset(dev->hw);
    if (st != DS18B20_OK) {
        return st;
    }

    if (!dev->match_rom) {
        return ow_write_byte(dev->hw, DS18B20_CMD_SKIP_ROM);
    }

    st = ow_write_byte(dev->hw, DS18B20_CMD_MATCH_ROM);
    for (uint8_t i = 0; i < DS18B20_ROM_SIZE && st == DS18B20_OK; i++) {
        st = ow_write_byte(dev->hw, dev->rom[i]);
    }
    return st;
}

/**
 * @brief  Converts a config register value to a resolution (only bits R1:R0 matter).
 * @param  config  Scratchpad byte 4.
 * @return Matching ::ds18b20_resolution_t.
 */
static ds18b20_resolution_t res_from_config(uint8_t config)
{
    return (ds18b20_resolution_t)((config & 0x60U) | 0x1FU);
}

/* ---------------------------------------------------------------- public API */

uint8_t ds18b20_crc8(const uint8_t *data, size_t size)
{
    uint8_t crc = 0;
    for (size_t i = 0; i < size; i++) {
        uint8_t inbyte = data[i];
        for (uint8_t j = 0; j < 8; j++) {
            uint8_t mix = (crc ^ inbyte) & 0x01U;
            crc >>= 1;
            if (mix) {
                crc ^= 0x8CU;
            }
            inbyte >>= 1;
        }
    }
    return crc;
}

ds18b20_status_t ds18b20_read_rom(ds18b20_hw_t *hw, uint8_t rom[DS18B20_ROM_SIZE])
{
    if (hw == NULL || rom == NULL) {
        return DS18B20_ERR_ARG;
    }

    ds18b20_status_t st = ds18b20_port_reset(hw);
    if (st == DS18B20_OK) {
        st = ow_write_byte(hw, DS18B20_CMD_READ_ROM);
    }
    if (st == DS18B20_OK) {
        st = ow_read_bytes(hw, rom, DS18B20_ROM_SIZE);
    }
    if (st == DS18B20_OK) {
        st = check_crc(rom, DS18B20_ROM_SIZE);
    }
    return st;
}

/**
 * @brief  Checks the family code and reads the current resolution of an addressed sensor.
 * @param  dev  Sensor handle with ROM and bus set.
 * @return ::DS18B20_OK on success, ::DS18B20_ERR_FAMILY if not a DS18B20, otherwise an error code.
 */
static ds18b20_status_t attach(ds18b20_t *dev)
{
    if (dev->rom[0] != DS18B20_FAMILY_CODE) {
        return DS18B20_ERR_FAMILY;
    }

    uint8_t sp[DS18B20_SCRATCHPAD_SIZE];
    ds18b20_status_t st = ds18b20_read_scratchpad(dev, sp);
    if (st == DS18B20_OK) {
        dev->resolution = res_from_config(sp[4]);
    }
    return st;
}

ds18b20_status_t ds18b20_init(ds18b20_t *dev, ds18b20_hw_t *hw)
{
    if (dev == NULL || hw == NULL) {
        return DS18B20_ERR_ARG;
    }

    memset(dev, 0, sizeof(*dev));
    dev->hw = hw;
    dev->resolution = DS18B20_RES_12BIT;

    ds18b20_status_t st = ds18b20_port_open(hw);
    if (st == DS18B20_OK) {
        st = ds18b20_read_rom(hw, dev->rom);
    }
    if (st == DS18B20_OK) {
        dev->match_rom = true;
        st = attach(dev);
    }
    return st;
}

ds18b20_status_t ds18b20_init_rom(ds18b20_t *dev, ds18b20_hw_t *hw, const uint8_t rom[DS18B20_ROM_SIZE])
{
    if (dev == NULL || hw == NULL || rom == NULL) {
        return DS18B20_ERR_ARG;
    }

    memset(dev, 0, sizeof(*dev));
    dev->hw = hw;
    dev->resolution = DS18B20_RES_12BIT;
    memcpy(dev->rom, rom, DS18B20_ROM_SIZE);
    dev->match_rom = true;

    if (check_crc(dev->rom, DS18B20_ROM_SIZE) != DS18B20_OK) {
        return DS18B20_ERR_ARG;
    }

    ds18b20_status_t st = ds18b20_port_open(hw);
    if (st == DS18B20_OK) {
        st = attach(dev);
    }
    return st;
}

ds18b20_status_t ds18b20_read_scratchpad(ds18b20_t *dev, uint8_t scratchpad[DS18B20_SCRATCHPAD_SIZE])
{
    if (dev == NULL || dev->hw == NULL || scratchpad == NULL) {
        return DS18B20_ERR_ARG;
    }

    ds18b20_status_t st = select_device(dev);
    if (st == DS18B20_OK) {
        st = ow_write_byte(dev->hw, DS18B20_CMD_READ_SCRATCHPAD);
    }
    if (st == DS18B20_OK) {
        st = ow_read_bytes(dev->hw, scratchpad, DS18B20_SCRATCHPAD_SIZE);
    }
    if (st == DS18B20_OK) {
        st = check_crc(scratchpad, DS18B20_SCRATCHPAD_SIZE);
    }
    return st;
}

ds18b20_status_t ds18b20_write_config(ds18b20_t *dev, int8_t th, int8_t tl, ds18b20_resolution_t res)
{
    if (dev == NULL || dev->hw == NULL) {
        return DS18B20_ERR_ARG;
    }
    if (res != DS18B20_RES_9BIT && res != DS18B20_RES_10BIT &&
        res != DS18B20_RES_11BIT && res != DS18B20_RES_12BIT) {
        return DS18B20_ERR_ARG;
    }

    ds18b20_status_t st = select_device(dev);
    if (st == DS18B20_OK) {
        st = ow_write_byte(dev->hw, DS18B20_CMD_WRITE_SCRATCHPAD);
    }
    if (st == DS18B20_OK) {
        st = ow_write_byte(dev->hw, (uint8_t)th);
    }
    if (st == DS18B20_OK) {
        st = ow_write_byte(dev->hw, (uint8_t)tl);
    }
    if (st == DS18B20_OK) {
        st = ow_write_byte(dev->hw, (uint8_t)res);
    }

    /* Read back to make sure the sensor took it. */
    uint8_t sp[DS18B20_SCRATCHPAD_SIZE];
    if (st == DS18B20_OK) {
        st = ds18b20_read_scratchpad(dev, sp);
    }
    if (st == DS18B20_OK) {
        if (sp[2] != (uint8_t)th || sp[3] != (uint8_t)tl || res_from_config(sp[4]) != res) {
            return DS18B20_ERR_BUS;
        }
        dev->resolution = res;
    }
    return st;
}

ds18b20_status_t ds18b20_set_resolution(ds18b20_t *dev, ds18b20_resolution_t res)
{
    uint8_t sp[DS18B20_SCRATCHPAD_SIZE];
    ds18b20_status_t st = ds18b20_read_scratchpad(dev, sp);
    if (st != DS18B20_OK) {
        return st;
    }
    return ds18b20_write_config(dev, (int8_t)sp[2], (int8_t)sp[3], res);
}

ds18b20_status_t ds18b20_save_config(ds18b20_t *dev)
{
    if (dev == NULL || dev->hw == NULL) {
        return DS18B20_ERR_ARG;
    }

    ds18b20_status_t st = select_device(dev);
    if (st == DS18B20_OK) {
        st = ow_write_byte(dev->hw, DS18B20_CMD_COPY_SCRATCHPAD);
    }
    if (st == DS18B20_OK) {
        ds18b20_port_delay_ms(10); /* EEPROM write time, sensor externally powered */
    }
    return st;
}

ds18b20_status_t ds18b20_start_conversion(ds18b20_t *dev)
{
    if (dev == NULL || dev->hw == NULL) {
        return DS18B20_ERR_ARG;
    }

    ds18b20_status_t st = select_device(dev);
    if (st == DS18B20_OK) {
        st = ow_write_byte(dev->hw, DS18B20_CMD_CONVERT_T);
    }
    return st;
}

ds18b20_status_t ds18b20_start_conversion_all(ds18b20_hw_t *hw)
{
    if (hw == NULL) {
        return DS18B20_ERR_ARG;
    }

    ds18b20_status_t st = ds18b20_port_reset(hw);
    if (st == DS18B20_OK) {
        st = ow_write_byte(hw, DS18B20_CMD_SKIP_ROM);
    }
    if (st == DS18B20_OK) {
        st = ow_write_byte(hw, DS18B20_CMD_CONVERT_T);
    }
    return st;
}

uint32_t ds18b20_conversion_time_ms(ds18b20_resolution_t res)
{
    switch (res) {
    case DS18B20_RES_9BIT:  return 94;
    case DS18B20_RES_10BIT: return 188;
    case DS18B20_RES_11BIT: return 375;
    case DS18B20_RES_12BIT:
    default:                return 750;
    }
}

ds18b20_status_t ds18b20_read_raw(ds18b20_t *dev, int16_t *raw)
{
    if (raw == NULL) {
        return DS18B20_ERR_ARG;
    }

    uint8_t sp[DS18B20_SCRATCHPAD_SIZE];
    ds18b20_status_t st = ds18b20_read_scratchpad(dev, sp);
    if (st != DS18B20_OK) {
        return st;
    }

    uint16_t value = ((uint16_t)sp[1] << 8) | sp[0];

    /* Below 12 bit the lowest bits are undefined. */
    switch (res_from_config(sp[4])) {
    case DS18B20_RES_9BIT:  value &= (uint16_t)~0x0007U; break;
    case DS18B20_RES_10BIT: value &= (uint16_t)~0x0003U; break;
    case DS18B20_RES_11BIT: value &= (uint16_t)~0x0001U; break;
    default: break;
    }

    *raw = (int16_t)value;
    return DS18B20_OK;
}

ds18b20_status_t ds18b20_read_temp(ds18b20_t *dev, float *temp_c)
{
    if (temp_c == NULL) {
        return DS18B20_ERR_ARG;
    }

    int16_t raw = 0;
    ds18b20_status_t st = ds18b20_read_raw(dev, &raw);
    if (st == DS18B20_OK) {
        *temp_c = (float)raw / 16.0f;
    }
    return st;
}

ds18b20_status_t ds18b20_measure(ds18b20_t *dev, float *temp_c)
{
    ds18b20_status_t st = ds18b20_start_conversion(dev);
    if (st != DS18B20_OK) {
        return st;
    }
    ds18b20_port_delay_ms(ds18b20_conversion_time_ms(dev->resolution));
    return ds18b20_read_temp(dev, temp_c);
}
