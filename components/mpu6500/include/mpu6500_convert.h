/**
 * @file mpu6500_convert.h
 * @brief MPU-6500 data decoding and unit conversion (Step 6, task 3b): register bytes -> counts -> mg and 0.01 deg/s.
 *
 * Pure computation: no ESP-IDF or I2C headers, so the same file is unit-tested without hardware (ADR-016).
 * The driver (mpu6500.h) includes this header and adds the esp_err_t error handling.
 *
 * Deviation DEV-005 (rule F3): these helpers do not check for NULL. Applications call mpu6500_read_raw(),
 * mpu6500_calibrate_gyro() and mpu6500_convert(), which check their arguments first.
 *
 * References: PS-MPU-6500A rev. 1.1 ("PS") and RM-MPU-6500A rev. 2.1 ("RM"), as in mpu6500.h.
 */
#ifndef MPU6500_CONVERT_H
#define MPU6500_CONVERT_H

#include <stdbool.h>
#include <stdint.h>

/** Length of the data block 0x3B..0x48: acceleration, temperature, angular rate (RM 4.22..4.24). */
#define MPU6500_DATA_LEN (14U)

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

/** Number of gyroscope axes. Index 0 = X, 1 = Y, 2 = Z in arrays. */
#define MPU6500_GYRO_AXES (3U)

/** Gyroscope output at rest, in sensor counts of the configured range. */
typedef struct {
    int16_t axis[MPU6500_GYRO_AXES];
} mpu6500_gyro_offset_t;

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
 * One sample in physical units. int32_t because +/-2000 deg/s is about +/-200000 in 0.01 deg/s, too large for int16_t.
 * Nominal sensitivity: the sensor's tolerance (PS 3.1, 3.2) and the accelerometer zero offset are not corrected.
 */
typedef struct {
    int32_t accel_x_mg;       /**< Acceleration, X axis, in mg (1000 = 1 g). */
    int32_t accel_y_mg;       /**< Acceleration, Y axis, in mg. */
    int32_t accel_z_mg;       /**< Acceleration, Z axis, in mg. */
    int32_t gyro_x_centi_dps; /**< Angular rate, X axis, in 0.01 deg/s. */
    int32_t gyro_y_centi_dps; /**< Angular rate, Y axis, in 0.01 deg/s. */
    int32_t gyro_z_centi_dps; /**< Angular rate, Z axis, in 0.01 deg/s. */
} mpu6500_sample_t;

/** @brief Combine two register bytes, high byte first, into one unsigned 16-bit value. */
uint16_t mpu6500_be16(uint8_t high, uint8_t low);

/**
 * @brief Decode the data block 0x3B..0x48 (16-bit two's complement, high byte first). Temperature is skipped.
 * @param[in]  data MPU6500_DATA_LEN bytes; must not be NULL.
 * @param[out] raw  Decoded counts; must not be NULL.
 */
void mpu6500_decode(const uint8_t data[MPU6500_DATA_LEN], mpu6500_raw_t *raw);

/**
 * @brief Subtract the gyroscope offset and convert to mg and 0.01 deg/s, rounded to the nearest unit (a tie rounds
 * away from zero).
 *
 * Integer arithmetic only; does not overflow for any input.
 *
 * @param[in]  raw         Raw sample; must not be NULL.
 * @param[in]  accel_range Range the sample was measured with.
 * @param[in]  gyro_range  Range the sample was measured with.
 * @param[in]  offset      Gyroscope offset, all 0 for none; must not be NULL.
 * @param[out] sample      Result, written only when the function returns true; must not be NULL.
 * @return false if a range is not one of the enum values.
 */
bool mpu6500_to_units(const mpu6500_raw_t *raw, mpu6500_accel_range_t accel_range, mpu6500_gyro_range_t gyro_range,
                      const mpu6500_gyro_offset_t *offset, mpu6500_sample_t *sample);

/** Largest angular rate accepted by mpu6500_gyro_to_counts(), in 0.01 deg/s: the widest range. */
#define MPU6500_GYRO_MAX_CENTI_DPS (200000)

/**
 * @brief Convert an angular rate to sensor counts, rounded to nearest. Used for limits given in physical units.
 * @param[in]  centi_dps Rate in 0.01 deg/s, 0..MPU6500_GYRO_MAX_CENTI_DPS.
 * @param[out] counts    Result, written only when the function returns true; must not be NULL.
 * @return false if the rate or the range is not valid.
 */
bool mpu6500_gyro_to_counts(int32_t centi_dps, mpu6500_gyro_range_t gyro_range, int32_t *counts);

#endif /* MPU6500_CONVERT_H */
