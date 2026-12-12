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

#include "bmp280_compensate.h"
#include "driver/i2c_master.h"
#include "esp_err.h"

/** Value of the "id" register (0xD0) on a BMP280 (datasheet 4.3.1). */
#define BMP280_CHIP_ID (0x58U)
/** Value of the same register on a BME280 (adds humidity); not supported yet, reported only. */
#define BMP280_CHIP_ID_BME280 (0x60U)

/**
 * Configuration passed by the application.
 * Implements: SRS-BMP-012
 */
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
 *         or the I2C driver error. ESP-IDF v6.1.1 returns ESP_ERR_INVALID_RESPONSE for a NACK and also for a transfer
 *         that timed out, ESP_ERR_INVALID_STATE if a stuck bus could not be cleared, ESP_ERR_TIMEOUT only if the bus
 *         lock was not free, and ESP_ERR_NO_MEM on allocation failure: ESP_ERR_TIMEOUT does not detect a stuck bus.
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

/** Fraction bits of bmp280_measurement_t.press_q24_8_pa: (value >> BMP280_PRESS_FRAC_BITS) = whole Pa. */
#define BMP280_PRESS_FRAC_BITS (8U)

/** Compensated result of one measurement (datasheet 3.11.3). Integers only: no float on the hot path. */
typedef struct {
    int32_t temp_centi_c;    /**< Temperature in 0.01 degC (2512 = 25.12 degC). */
    uint32_t press_q24_8_pa; /**< Pressure in Pa, unsigned Q24.8 (value / 256 = Pa). */
} bmp280_measurement_t;

/**
 * @brief Convert a raw measurement into temperature and pressure with the calibration data read at init.
 *
 * No I2C access, no blocking: pure computation (bmp280_compensate.h). Temperature is computed first because the
 * pressure formula needs its t_fine, so both values must come from the same bmp280_read_raw() result.
 *
 * @param[in]  sensor Instance initialised by bmp280_init() (its calibration data is used).
 * @param[in]  raw    Result of bmp280_read_raw().
 * @param[out] out    Compensated values; written only on ESP_OK.
 * @return ESP_OK, ESP_ERR_INVALID_ARG for NULL, ESP_ERR_INVALID_STATE if the sensor is not initialised,
 *         ESP_ERR_INVALID_RESPONSE if the pressure formula could not produce a value (returned 0).
 */
esp_err_t bmp280_compensate(const bmp280_t *sensor, const bmp280_raw_t *raw, bmp280_measurement_t *out);

#endif /* BMP280_H */
