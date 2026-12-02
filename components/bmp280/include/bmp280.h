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

/** Driver instance. Owned by the caller (static storage); fields are private to bmp280.c. */
typedef struct {
    i2c_master_dev_handle_t dev; /**< NULL until bmp280_init() succeeds. */
    int32_t timeout_ms;          /**< Copied from the config. */
    uint8_t chip_id;             /**< Value read from register 0xD0. */
} bmp280_t;

/**
 * @brief Attach the sensor to the bus and verify its chip ID.
 * @param[out] sensor Driver instance to initialise. Must not be NULL.
 * @param[in]  cfg    Bus, address and timing. Must not be NULL; cfg->bus must not be NULL.
 * @return ESP_OK if a BMP280 answered with chip ID 0x58,
 *         ESP_ERR_INVALID_ARG for a NULL pointer or NULL bus,
 *         ESP_ERR_NOT_SUPPORTED if the device answered with another chip ID (e.g. 0x60 = BME280),
 *         or the I2C driver error (ESP_ERR_INVALID_RESPONSE on NACK, ESP_ERR_TIMEOUT, ESP_ERR_NO_MEM).
 *         On any error the sensor is left detached (sensor->dev == NULL).
 */
esp_err_t bmp280_init(bmp280_t *sensor, const bmp280_config_t *cfg);

#endif /* BMP280_H */
