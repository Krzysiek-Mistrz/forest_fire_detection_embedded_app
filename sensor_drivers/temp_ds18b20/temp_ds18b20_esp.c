/**
 * @file    temp_ds18b20_esp.c
 * @brief   DS18B20 driver - ESP32-S3 backend (ESP-IDF).
 *
 * 1-Wire is bit-banged on one GPIO in open-drain input/output mode. Slot timing follows
 * the Maxim standard-speed recommendations (AN126). The timing-critical part of every
 * slot runs inside a spinlock critical section so interrupts and the other core's
 * scheduler cannot stretch it; the longest section is ~70 us.
 *
 * @par Requirements
 * DQ on any GPIO that can be an output (not 35-37 on octal-PSRAM modules, not strapping
 * pins), external 4.7k pull-up to 3.3V.
 */

#include "temp_ds18b20.h"

#if defined(DS18B20_PLATFORM_ESP32)

#include "esp_rom_sys.h"
#include "freertos/task.h"

/**
 * @name Standard-speed slot timing in us (Maxim AN126)
 * @{
 */
#define OW_T_A  6    /**< Write 1 / read: low time. */
#define OW_T_B  64   /**< Write 1: recovery. */
#define OW_T_C  60   /**< Write 0: low time. */
#define OW_T_D  10   /**< Write 0: recovery. */
#define OW_T_E  9    /**< Read: release to sample. */
#define OW_T_F  55   /**< Read: rest of slot. */
#define OW_T_H  480  /**< Reset: low time. */
#define OW_T_I  70   /**< Reset: release to presence sample. */
#define OW_T_J  410  /**< Reset: rest of presence window. */
/** @} */

/** @brief Pulls DQ low. @param hw Bus description. */
static inline void dq_low(const ds18b20_hw_t *hw)  { gpio_set_level(hw->pin, 0); }

/** @brief Releases DQ (pull-up takes it high). @param hw Bus description. */
static inline void dq_release(const ds18b20_hw_t *hw) { gpio_set_level(hw->pin, 1); }

/** @brief Samples DQ. @param hw Bus description. @return Line level, 0 or 1. */
static inline int  dq_read(const ds18b20_hw_t *hw) { return gpio_get_level(hw->pin); }

ds18b20_status_t ds18b20_port_open(ds18b20_hw_t *hw)
{
    if (hw == NULL || !GPIO_IS_VALID_OUTPUT_GPIO(hw->pin)) {
        return DS18B20_ERR_ARG;
    }

    portMUX_INITIALIZE(&hw->lock);

    gpio_config_t cfg = {
        .pin_bit_mask = 1ULL << hw->pin,
        .mode         = GPIO_MODE_INPUT_OUTPUT_OD,
        .pull_up_en   = hw->internal_pullup ? GPIO_PULLUP_ENABLE : GPIO_PULLUP_DISABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type    = GPIO_INTR_DISABLE,
    };
    if (gpio_config(&cfg) != ESP_OK) {
        return DS18B20_ERR_BUS;
    }

    dq_release(hw);
    esp_rom_delay_us(OW_T_H); /* Let the line settle high. */
    return DS18B20_OK;
}

ds18b20_status_t ds18b20_port_reset(ds18b20_hw_t *hw)
{
    /* Line must idle high, otherwise it is shorted or the pull-up is missing. */
    if (dq_read(hw) == 0) {
        return DS18B20_ERR_NO_DEVICE;
    }

    /* The reset pulse has only a minimum length, so it may be preempted. */
    dq_low(hw);
    esp_rom_delay_us(OW_T_H);

    portENTER_CRITICAL(&hw->lock);
    dq_release(hw);
    esp_rom_delay_us(OW_T_I);
    int presence = (dq_read(hw) == 0);
    portEXIT_CRITICAL(&hw->lock);

    esp_rom_delay_us(OW_T_J);

    /* After the presence window the sensor must have released the line. */
    if (dq_read(hw) == 0) {
        return DS18B20_ERR_NO_DEVICE;
    }
    return presence ? DS18B20_OK : DS18B20_ERR_NO_DEVICE;
}

ds18b20_status_t ds18b20_port_write_bit(ds18b20_hw_t *hw, uint8_t bit)
{
    portENTER_CRITICAL(&hw->lock);
    dq_low(hw);
    if (bit) {
        esp_rom_delay_us(OW_T_A);
        dq_release(hw);
        portEXIT_CRITICAL(&hw->lock);
        esp_rom_delay_us(OW_T_B);
    } else {
        esp_rom_delay_us(OW_T_C);
        dq_release(hw);
        portEXIT_CRITICAL(&hw->lock);
        esp_rom_delay_us(OW_T_D);
    }
    return DS18B20_OK;
}

ds18b20_status_t ds18b20_port_read_bit(ds18b20_hw_t *hw, uint8_t *bit)
{
    portENTER_CRITICAL(&hw->lock);
    dq_low(hw);
    esp_rom_delay_us(OW_T_A);
    dq_release(hw);
    esp_rom_delay_us(OW_T_E);
    int level = dq_read(hw);
    portEXIT_CRITICAL(&hw->lock);

    esp_rom_delay_us(OW_T_F);
    *bit = level ? 1U : 0U;
    return DS18B20_OK;
}

void ds18b20_port_delay_ms(uint32_t ms)
{
    TickType_t ticks = pdMS_TO_TICKS(ms);
    if (ticks * portTICK_PERIOD_MS < ms) {
        ticks++; /* Round up: with a 100 Hz tick 94 ms would become 90 ms. */
    }
    vTaskDelay(ticks > 0 ? ticks : 1);
}

#endif /* DS18B20_PLATFORM_ESP32 */
