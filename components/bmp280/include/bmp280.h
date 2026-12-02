/**
 * @file bmp280.h
 * @brief Bosch BMP280 pressure/temperature sensor driver over I2C (Step 5).
 *
 * Register map and values: Bosch BMP280 datasheet BST-BMP280-DS001, section 4.3 (memory map)
 * and section 5.2 (I2C interface).
 *
 * The driver does not know pins or addresses: the application passes them in bmp280_config_t,
 * so the component has no dependency on app_config.h.
 */
#ifndef BMP280_H
#define BMP280_H

#include <stdint.h>

#include "driver/i2c_master.h"
#include "esp_err.h"

/** Value of the "id" register (0xD0) on a BMP280 (datasheet 4.3.1). */
#define BMP280_CHIP_ID (0x58U)
/** Value of the same register on a BME280 (adds humidity); not supported yet, reported only. */
#define BMP280_CHIP_ID_BME280 (0x60U)

/** Configuration passed by the application. */
typedef struct {
    i2c_master_bus_handle_t bus; /**< Bus created by the application (app_i2c). */
    uint16_t addr;               /**< 7-bit address: 0x76 (SDO=GND) or 0x77 (SDO=VDDIO). */
    uint32_t scl_speed_hz;       /**< SCL clock for this device. */
    int32_t timeout_ms;          /**< Timeout of one I2C transfer. */
} bmp280_config_t;

/**
 * Factory trimming parameters (datasheet 3.11.2), read once at init from registers 0x88..0x9F.
 * Each value is 16 bits, stored LSB first. Field names map to the datasheet names (dig_t1 = dig_T1).
 */
typedef struct {
    uint16_t dig_t1; /**< 0x88/0x89, unsigned. */
    int16_t dig_t2;  /**< 0x8A/0x8B, signed. */
    int16_t dig_t3;  /**< 0x8C/0x8D, signed. */
    uint16_t dig_p1; /**< 0x8E/0x8F, unsigned; divisor in the pressure formula, never 0 on a good part. */
    int16_t dig_p2;  /**< 0x90/0x91, signed. */
    int16_t dig_p3;  /**< 0x92/0x93, signed. */
    int16_t dig_p4;  /**< 0x94/0x95, signed. */
    int16_t dig_p5;  /**< 0x96/0x97, signed. */
    int16_t dig_p6;  /**< 0x98/0x99, signed. */
    int16_t dig_p7;  /**< 0x9A/0x9B, signed. */
    int16_t dig_p8;  /**< 0x9C/0x9D, signed. */
    int16_t dig_p9;  /**< 0x9E/0x9F, signed. */
} bmp280_calib_t;

/**
 * Raw (uncompensated) ADC outputs of one measurement, right-aligned 20-bit values (datasheet 3.9, tables 24-25).
 * Unsigned on the wire; stored as int32_t because the compensation formula (datasheet 3.11.3, task 3c) does
 * signed arithmetic on them, and 20 bits fit either way.
 */
typedef struct {
    int32_t adc_t; /**< ut[19:0] from 0xFA..0xFC. */
    int32_t adc_p; /**< up[19:0] from 0xF7..0xF9. */
} bmp280_raw_t;

/** Driver instance. Owned by the caller (static storage); fields are private to bmp280.c. */
typedef struct {
    i2c_master_dev_handle_t dev; /**< NULL until bmp280_init() succeeds. */
    int32_t timeout_ms;          /**< Copied from the config. */
    uint8_t chip_id;             /**< Value read from register 0xD0. */
    bmp280_calib_t calib;        /**< Valid only after bmp280_init() returned ESP_OK. */
} bmp280_t;

/**
 * @brief Attach the sensor to the bus, verify its chip ID, read its calibration data and write the measurement
 *        settings (temperature x1, pressure x1, IIR filter off), leaving the sensor in sleep mode.
 * @param[out] sensor Driver instance to initialise. Must not be NULL.
 * @param[in]  cfg    Bus, address and timing. Must not be NULL; cfg->bus must not be NULL.
 * @return ESP_OK if a BMP280 answered with chip ID 0x58, plausible calibration data, and read back the settings,
 *         ESP_ERR_INVALID_ARG for a NULL pointer or NULL bus,
 *         ESP_ERR_NOT_SUPPORTED if the device answered with another chip ID (e.g. 0x60 = BME280),
 *         ESP_ERR_INVALID_RESPONSE if dig_T1 or dig_P1 read as 0 (bus fault or bad part) or a settings register
 *         read back a different value,
 *         or the I2C driver error (ESP_ERR_INVALID_RESPONSE on NACK, ESP_ERR_TIMEOUT, ESP_ERR_NO_MEM).
 *         On any error the sensor is left detached (sensor->dev == NULL).
 */
esp_err_t bmp280_init(bmp280_t *sensor, const bmp280_config_t *cfg);

/**
 * @brief Start one forced-mode measurement and return immediately (no waiting).
 *
 * Writes ctrl_meas = forced mode: one I2C write, blocking for at most cfg->timeout_ms. The conversion takes at most
 * 6.4 ms with x1/x1 oversampling (datasheet table 13); afterwards the sensor returns to sleep by itself (datasheet
 * 3.6.2). Poll the result with bmp280_read_raw(); when and for how long is the caller's choice (ADR-013).
 *
 * @param[in] sensor Instance initialised by bmp280_init().
 * @return ESP_OK, ESP_ERR_INVALID_ARG for NULL, ESP_ERR_INVALID_STATE if the sensor is not initialised,
 *         or the I2C driver error.
 */
esp_err_t bmp280_start_measurement(const bmp280_t *sensor);

/**
 * @brief Read the raw result of the measurement started by bmp280_start_measurement().
 *
 * Reads status (0xF3) and ctrl_meas (0xF4) in one burst. The conversion is done when the sensor has put itself back
 * to sleep (mode bits 00) and "measuring" (bit 3) is 0. Then reads 0xF7..0xFC in one burst so pressure and
 * temperature come from the same conversion (datasheet 3.9). Blocks for at most two I2C transfers
 * (2 x cfg->timeout_ms).
 * Call only after bmp280_start_measurement(): before any start the sensor also reads as asleep, and the data
 * registers hold an older result.
 *
 * @param[in]  sensor Instance initialised by bmp280_init().
 * @param[out] raw    Raw values; written only on ESP_OK.
 * @return ESP_OK,
 *         ESP_ERR_NOT_FINISHED if the conversion is still running (call again later; the caller bounds the wait),
 *         ESP_ERR_INVALID_RESPONSE if the oversampling fields of ctrl_meas lost their value (sensor reset or bus
 *         fault; the next bmp280_start_measurement() writes them again),
 *         ESP_ERR_INVALID_STATE if the sensor is not initialised, ESP_ERR_INVALID_ARG for NULL,
 *         or the I2C driver error.
 */
esp_err_t bmp280_read_raw(const bmp280_t *sensor, bmp280_raw_t *raw);

#endif /* BMP280_H */
