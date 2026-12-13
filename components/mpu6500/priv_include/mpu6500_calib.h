/**
 * @file mpu6500_calib.h
 * @brief Gyroscope zero calibration (Step 6, task 4a): average and plausibility check of samples taken at rest.
 *
 * Pure computation without ESP-IDF or I2C headers, unit-tested in QEMU (ADR-016). Private to the component: the driver
 * takes the samples and checks the pointers, so these functions do not check for NULL.
 *
 * Usage: start, add every sample, finish.
 */
#ifndef MPU6500_CALIB_H
#define MPU6500_CALIB_H

#include <stdbool.h>
#include <stdint.h>

#include "mpu6500_convert.h"

/**
 * Running statistics. Samples are not stored, so the sample count does not change the memory use.
 * The sum cannot overflow: 2^32 samples of magnitude 2^15 need 48 bits.
 */
typedef struct {
    uint32_t count;                 /**< Samples added since the start. */
    int64_t sum[MPU6500_GYRO_AXES]; /**< Sum of the counts per axis. */
    int16_t min[MPU6500_GYRO_AXES]; /**< Smallest count per axis. */
    int16_t max[MPU6500_GYRO_AXES]; /**< Largest count per axis. */
} mpu6500_gyro_calib_t;

/** Limits in sensor counts of the configured range. A value equal to its limit is accepted. */
typedef struct {
    int32_t max_spread; /**< Largest accepted max - min per axis: a larger one means the sensor was moved. */
    int32_t max_offset; /**< Largest accepted absolute average per axis. */
} mpu6500_gyro_calib_limits_t;

/**
 * @brief Convert limits from 0.01 deg/s to counts of the given range.
 * @param[in]  max_spread_centi_dps 0..MPU6500_GYRO_MAX_CENTI_DPS.
 * @param[in]  max_offset_centi_dps 0..MPU6500_GYRO_MAX_CENTI_DPS.
 * @param[out] limits               Written only when the function returns true.
 * @return false if a limit or the range is not valid.
 */
bool mpu6500_gyro_calib_make_limits(int32_t max_spread_centi_dps, int32_t max_offset_centi_dps,
                                    mpu6500_gyro_range_t gyro_range, mpu6500_gyro_calib_limits_t *limits);

/** @brief Clear the statistics. */
void mpu6500_gyro_calib_start(mpu6500_gyro_calib_t *calib);

/** @brief Add the angular rates of one raw sample. */
void mpu6500_gyro_calib_add(mpu6500_gyro_calib_t *calib, const mpu6500_raw_t *raw);

/**
 * @brief Check the samples and calculate the average, rounded to the nearest count (a tie rounds away from zero).
 *
 * A slow constant rotation within max_offset cannot be told apart from an offset and is accepted. The same is true for
 * a sensor whose output is frozen (spread 0).
 *
 * @param[out] offset Average per axis; written only when the function returns true.
 * @return false without samples, or if the spread or the absolute average of any axis exceeds its limit.
 */
bool mpu6500_gyro_calib_finish(const mpu6500_gyro_calib_t *calib, const mpu6500_gyro_calib_limits_t *limits,
                               mpu6500_gyro_offset_t *offset);

#endif /* MPU6500_CALIB_H */
