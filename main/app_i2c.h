/**
 * @file app_i2c.h
 * @brief I2C master bus: owns the bus handle and scans for devices (Step 4).
 */
#ifndef APP_I2C_H
#define APP_I2C_H

#include <stdint.h>

#include "driver/i2c_master.h"
#include "esp_err.h"

/**
 * @brief Create the I2C master bus on the pins from app_config.h.
 * @return ESP_OK, or the error from the I2C driver.
 */
esp_err_t app_i2c_init(void);

/**
 * @brief Probe every 7-bit address from APP_I2C_SCAN_ADDR_FIRST to APP_I2C_SCAN_ADDR_LAST and log each
 *        device that answers with ACK.
 * @param[out] found_count Number of devices found; written on ESP_OK only. Must not be NULL.
 * @return ESP_OK when the scan completed (even if nothing answered),
 *         ESP_ERR_INVALID_ARG if found_count is NULL,
 *         ESP_ERR_INVALID_STATE if app_i2c_init() has not succeeded,
 *         ESP_ERR_TIMEOUT if a probe timed out (no pull-ups, or a line held low): the scan stops there.
 */
esp_err_t app_i2c_scan(uint32_t *found_count);

/**
 * @brief Bus handle for sensor drivers (bmp280_init(), ...), which attach their device to it.
 * @return The handle, or NULL if app_i2c_init() has not succeeded. Callers must check for NULL.
 */
i2c_master_bus_handle_t app_i2c_get_bus(void);

#endif /* APP_I2C_H */
