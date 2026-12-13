/**
 * @file mpu6500_calib.c
 * @brief Gyroscope zero calibration (Step 6, task 4a). See mpu6500_calib.h.
 *
 * Implements: SRS-NFR-001, SRS-NFR-002 (whole file)
 */
#include "mpu6500_calib.h"

/**
 * @brief sum / count, rounded to the nearest integer, ties away from zero.
 * @param count Greater than 0.
 * @return Lies between the smallest and the largest sample, so it fits int16_t.
 *
 * Implements: SRS-MPU-013
 */
static int16_t average_rounded(int64_t sum, uint32_t count)
{
    const int64_t divisor = (int64_t)count;
    const int64_t half = divisor / 2;
    const int64_t average = (sum >= 0) ? ((sum + half) / divisor) : ((sum - half) / divisor);

    return (int16_t)average;
}

/* Implements: SRS-MPU-014 */
bool mpu6500_gyro_calib_make_limits(int32_t max_spread_centi_dps, int32_t max_offset_centi_dps,
                                    mpu6500_gyro_range_t gyro_range, mpu6500_gyro_calib_limits_t *limits)
{
    mpu6500_gyro_calib_limits_t result = {0};
    const bool spread_ok = mpu6500_gyro_to_counts(max_spread_centi_dps, gyro_range, &result.max_spread);
    const bool offset_ok = mpu6500_gyro_to_counts(max_offset_centi_dps, gyro_range, &result.max_offset);
    const bool valid = spread_ok && offset_ok;

    if (valid) {
        *limits = result;
    }

    return valid;
}

/* Implements: SRS-MPU-013 */
void mpu6500_gyro_calib_start(mpu6500_gyro_calib_t *calib)
{
    calib->count = 0U;
    for (uint32_t i = 0U; i < MPU6500_GYRO_AXES; i++) {
        calib->sum[i] = 0;
        /* Inverted limits: the first sample replaces both. */
        calib->min[i] = INT16_MAX;
        calib->max[i] = INT16_MIN;
    }
}

/* Implements: SRS-MPU-013, SRS-MPU-014 */
void mpu6500_gyro_calib_add(mpu6500_gyro_calib_t *calib, const mpu6500_raw_t *raw)
{
    const int16_t rate[MPU6500_GYRO_AXES] = {raw->gyro_x, raw->gyro_y, raw->gyro_z};

    for (uint32_t i = 0U; i < MPU6500_GYRO_AXES; i++) {
        calib->sum[i] += rate[i];
        if (rate[i] < calib->min[i]) {
            calib->min[i] = rate[i];
        }
        if (rate[i] > calib->max[i]) {
            calib->max[i] = rate[i];
        }
    }
    calib->count++;
}

/* Implements: SRS-MPU-013, SRS-MPU-014 */
bool mpu6500_gyro_calib_finish(const mpu6500_gyro_calib_t *calib, const mpu6500_gyro_calib_limits_t *limits,
                               mpu6500_gyro_offset_t *offset)
{
    mpu6500_gyro_offset_t result = {0};
    bool valid = (calib->count > 0U);

    for (uint32_t i = 0U; (i < MPU6500_GYRO_AXES) && valid; i++) {
        /* int32_t: the spread can be 65535 and the magnitude 32768, both too large for int16_t. */
        const int32_t spread = (int32_t)calib->max[i] - (int32_t)calib->min[i];

        result.axis[i] = average_rounded(calib->sum[i], calib->count);

        const int32_t average = (int32_t)result.axis[i];
        const int32_t magnitude = (average >= 0) ? average : -average;

        valid = (spread <= limits->max_spread) && (magnitude <= limits->max_offset);
    }

    if (valid) {
        *offset = result;
    }

    return valid;
}
