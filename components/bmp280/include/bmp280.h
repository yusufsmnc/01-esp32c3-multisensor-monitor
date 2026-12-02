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

#endif /* BMP280_H */
