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

/** Accelerometer full-scale range (RM 4.7). A wider range avoids clipping, a narrower one has a finer resolution. */
typedef enum {
    MPU6500_ACCEL_RANGE_2G = 0, /**< 16384 LSB/g (PS 3.2) */
    MPU6500_ACCEL_RANGE_4G,     /**< 8192 LSB/g */
    MPU6500_ACCEL_RANGE_8G,     /**< 4096 LSB/g */
    MPU6500_ACCEL_RANGE_16G     /**< 2048 LSB/g */
} mpu6500_accel_range_t;

/** Gyroscope full-scale range (RM 4.6). */
typedef enum {
    MPU6500_GYRO_RANGE_250DPS = 0, /**< 131 LSB/(deg/s) (PS 3.1) */
    MPU6500_GYRO_RANGE_500DPS,     /**< 65.5 LSB/(deg/s) */
    MPU6500_GYRO_RANGE_1000DPS,    /**< 32.8 LSB/(deg/s) */
    MPU6500_GYRO_RANGE_2000DPS     /**< 16.4 LSB/(deg/s) */
} mpu6500_gyro_range_t;

/** Number of consecutive settings registers, 0x19..0x1D. */
#define MPU6500_SETTINGS_LEN (5U)

/**
 * Configuration passed by the application. The bus handle (not NULL) and the two ranges are checked; the other
 * values are preconditions, normally compile-time constants.
 * Implements: SRS-MPU-012
 */
typedef struct {
    i2c_master_bus_handle_t bus; /**< Bus created by the application (app_i2c). */
    uint16_t addr;               /**< 7-bit address: 0x68 (AD0 = GND) or 0x69 (AD0 = VDDIO), PS 3.3. */
    uint32_t scl_speed_hz;       /**< SCL clock for this device, at most 400 kHz (PS 3.3). */
    int32_t timeout_ms;          /**< Timeout of one I2C transfer, not range-checked. Must be at least one FreeRTOS tick
                                  (10 ms at 100 Hz, smaller values become 0) and never -1 (waits forever). */
    mpu6500_accel_range_t accel_range; /**< Accelerometer full-scale range. */
    mpu6500_gyro_range_t gyro_range;   /**< Gyroscope full-scale range. */
} mpu6500_config_t;

/** Driver instance. Owned by the caller (static storage); fields are private to mpu6500.c. */
typedef struct {
    i2c_master_dev_handle_t dev;            /**< NULL until mpu6500_init() succeeds. */
    int32_t timeout_ms;                     /**< Copied from the config. */
    uint8_t who_am_i;                       /**< Value read from register 0x75. */
    uint8_t settings[MPU6500_SETTINGS_LEN]; /**< Values written to registers 0x19..0x1D at init. */
} mpu6500_t;

/** One raw sample in sensor counts. The scale depends on the configured ranges. */
typedef struct {
    int16_t accel_x; /**< Acceleration, X axis. */
    int16_t accel_y; /**< Acceleration, Y axis. */
    int16_t accel_z; /**< Acceleration, Z axis. */
    int16_t gyro_x;  /**< Angular rate, X axis. */
    int16_t gyro_y;  /**< Angular rate, Y axis. */
    int16_t gyro_z;  /**< Angular rate, Z axis. */
} mpu6500_raw_t;

/**
 * @brief Attach the sensor to the bus, verify its identity, write the measurement settings and read them back.
 *
 * The sensor needs up to 100 ms after power-up before its registers can be accessed (PS 3.3). The caller must wait;
 * the driver does not know when power was applied. The registers 0x19..0x1D, 0x6B and 0x6C are written
 * without relying on their reset values, because an ESP32 reset does not reset the sensor. For the same reason the
 * gyroscope offsets (0x13..0x18), FIFO_EN (0x23) and USER_CTRL (0x6A) are cleared (ADR-021). Other registers are not
 * written. The accelerometer offsets (0x77..0x7E) are only read and logged, because they probably hold factory values:
 * values left there by an earlier firmware stay until the sensor loses power.
 *
 * Fixed settings (ADR-020): 100 Hz sample rate, 41 Hz low-pass filter for accelerometer and gyroscope.
 *
 * @param[out] sensor Driver instance to initialise. Must not be NULL.
 * @param[in]  cfg    Bus, address, timing and ranges. Set both ranges: an omitted one is 0, i.e. 2 g or 250 deg/s.
 *                    Must not be NULL; cfg->bus must not be NULL.
 * @return ESP_OK if the device answered with WHO_AM_I = 0x70 and read back all written registers,
 *         ESP_ERR_INVALID_ARG for a NULL pointer, a NULL bus or an unknown range,
 *         ESP_ERR_NOT_SUPPORTED if the device answered with another value,
 *         ESP_ERR_INVALID_RESPONSE if a register read back a different value,
 *         or the I2C driver error. ESP-IDF v6.1.1 returns ESP_ERR_INVALID_RESPONSE for a NACK and also for a transfer
 *         that timed out, ESP_ERR_INVALID_STATE if a stuck bus could not be cleared, ESP_ERR_TIMEOUT only if the bus
 *         lock was not free, and ESP_ERR_NO_MEM on allocation failure: ESP_ERR_TIMEOUT does not detect a stuck bus.
 *         On any error the sensor is left detached (sensor->dev == NULL).
 */
esp_err_t mpu6500_init(mpu6500_t *sensor, const mpu6500_config_t *cfg);

/**
 * @brief Read acceleration and angular rate of all axes in one burst.
 *
 * Blocks for one I2C transfer, bounded by timeout_ms. Does not wait for new data: the sensor updates its registers at
 * 100 Hz, so calls less than 10 ms apart can return the same sample.
 *
 * Limitation: a sensor that lost power after mpu6500_init() answers with ESP_OK, but at 2 g / 250 deg/s and without
 * filter. This is not detected yet (SRS-MPU-011).
 *
 * @param[in]  sensor Instance initialised by mpu6500_init().
 * @param[out] raw    Raw sample; written only on ESP_OK.
 * @return ESP_OK, ESP_ERR_INVALID_ARG for NULL, ESP_ERR_INVALID_STATE if the sensor is not initialised,
 *         or the I2C driver error (see mpu6500_init()).
 */
esp_err_t mpu6500_read_raw(const mpu6500_t *sensor, mpu6500_raw_t *raw);

#endif /* MPU6500_H */
