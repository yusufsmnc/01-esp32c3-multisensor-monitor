/**
 * @file mpu6500.h
 * @brief InvenSense MPU-6500 accelerometer/gyroscope driver over I2C (Step 6).
 *
 * Register map and values: InvenSense RM-MPU-6500A rev. 2.1 ("RM"); electrical limits: PS-MPU-6500A rev. 1.1 ("PS").
 * The project's GY-521 module is labelled MPU-6050 but carries an MPU-6500 (ADR-019). The two differ in identity,
 * reset values and the accelerometer filter, so an MPU-6050 is rejected instead of being driven with wrong settings.
 *
 * The driver does not know pins or addresses: the application passes them in mpu6500_config_t,
 * so the component has no dependency on app_config.h.
 */
#ifndef MPU6500_H
#define MPU6500_H

#include <stdint.h>

#include "driver/i2c_master.h"
#include "esp_err.h"

/** Value of the WHO_AM_I register (RM 4.38): a fixed device ID, not the I2C address. An MPU-6050 reads 0x68. */
#define MPU6500_WHO_AM_I_VALUE (0x70U)

/**
 * Configuration passed by the application. Only the bus handle is checked (not NULL); the other values are
 * preconditions, normally compile-time constants.
 * Implements: SRS-MPU-012
 */
typedef struct {
    i2c_master_bus_handle_t bus; /**< Bus created by the application (app_i2c). */
    uint16_t addr;               /**< 7-bit address: 0x68 (AD0 = GND) or 0x69 (AD0 = VDDIO), PS 3.3. */
    uint32_t scl_speed_hz;       /**< SCL clock for this device, at most 400 kHz (PS 3.3). */
    int32_t timeout_ms;          /**< Timeout of one I2C transfer, not range-checked. Must be at least one FreeRTOS tick
                                  (10 ms at 100 Hz, smaller values become 0) and never -1 (waits forever). */
} mpu6500_config_t;

/** Driver instance. Owned by the caller (static storage); fields are private to mpu6500.c. */
typedef struct {
    i2c_master_dev_handle_t dev; /**< NULL until mpu6500_init() succeeds. */
    int32_t timeout_ms;          /**< Copied from the config. */
    uint8_t who_am_i;            /**< Value read from register 0x75. */
} mpu6500_t;

/**
 * @brief Attach the sensor to the bus and verify its identity.
 *
 * The sensor needs up to 100 ms after power-up before its registers can be accessed (PS 3.3). The caller must wait;
 * the driver does not know when power was applied. No register is written:
 * the sensor keeps its current settings.
 *
 * @param[out] sensor Driver instance to initialise. Must not be NULL.
 * @param[in]  cfg    Bus, address and timing. Must not be NULL; cfg->bus must not be NULL.
 * @return ESP_OK if the device answered with WHO_AM_I = 0x70,
 *         ESP_ERR_INVALID_ARG for a NULL pointer or NULL bus,
 *         ESP_ERR_NOT_SUPPORTED if the device answered with another value,
 *         or the I2C driver error. ESP-IDF v6.1.1 returns ESP_ERR_INVALID_RESPONSE for a NACK and also for a transfer
 *         that timed out, ESP_ERR_INVALID_STATE if a stuck bus could not be cleared, ESP_ERR_TIMEOUT only if the bus
 *         lock was not free, and ESP_ERR_NO_MEM on allocation failure: ESP_ERR_TIMEOUT does not detect a stuck bus.
 *         On any error the sensor is left detached (sensor->dev == NULL).
 */
esp_err_t mpu6500_init(mpu6500_t *sensor, const mpu6500_config_t *cfg);

#endif /* MPU6500_H */
