/**
 * @file mpu6500_convert.c
 * @brief MPU-6500 data decoding and unit conversion (Step 6, task 3b). See mpu6500_convert.h.
 *
 * Implements: SRS-NFR-001, SRS-NFR-002 (whole file)
 */
#include "mpu6500_convert.h"

/** Position of the high byte of each value in the data block. Bytes 6 and 7 are the temperature, not used. */
#define MPU6500_IDX_ACCEL_X (0U)
#define MPU6500_IDX_ACCEL_Y (2U)
#define MPU6500_IDX_ACCEL_Z (4U)
#define MPU6500_IDX_GYRO_X  (8U)
#define MPU6500_IDX_GYRO_Y  (10U)
#define MPU6500_IDX_GYRO_Z  (12U)

/** Output units per g: mg. */
#define ACCEL_UNITS_PER_G (1000)
/** Accelerometer sensitivity in LSB/g (PS 3.2). */
#define ACCEL_LSB_PER_G_2G  (16384)
#define ACCEL_LSB_PER_G_4G  (8192)
#define ACCEL_LSB_PER_G_8G  (4096)
#define ACCEL_LSB_PER_G_16G (2048)

/** Output units (0.01 deg/s) per 10 deg/s. Matches the sensitivities below, which are per 10 deg/s as well. */
#define GYRO_UNITS_PER_10DPS (1000)
/** Gyroscope sensitivity in LSB per 10 deg/s: ten times the value in PS 3.1, so that 65.5, 32.8, 16.4 are integers. */
#define GYRO_LSB_PER_10DPS_250  (1310)
#define GYRO_LSB_PER_10DPS_500  (655)
#define GYRO_LSB_PER_10DPS_1000 (328)
#define GYRO_LSB_PER_10DPS_2000 (164)

/* Implements: SRS-MPU-009, SRS-MPU-016, SRS-MPU-017 (helper) */
uint16_t mpu6500_be16(uint8_t high, uint8_t low)
{
    const uint32_t value = ((uint32_t)high << 8U) | (uint32_t)low;

    return (uint16_t)value;
}

/**
 * @brief Decode a 16-bit two's complement value, high byte first, without an implementation-defined cast.
 *
 * Implements: SRS-MPU-009
 */
static int16_t be16_signed(uint8_t high, uint8_t low)
{
    int32_t value = (int32_t)mpu6500_be16(high, low);

    if (value > INT16_MAX) {
        value -= 65536; /* 2^16: 0x8000..0xFFFF are the values -32768..-1. */
    }

    return (int16_t)value;
}

/**
 * @brief raw * units / lsb, rounded to the nearest integer, ties away from zero.
 *
 * C division truncates toward zero, so half the divisor is added with the sign of the product. Rounding is then the
 * same for +x and -x and adds no bias to a signal around zero.
 * No overflow: |raw * units| <= 32768 * 1000, and adding lsb / 2 (at most 8192) stays far below INT32_MAX.
 *
 * @param lsb Sensitivity, greater than 0.
 *
 * Implements: SRS-MPU-010
 */
static int32_t scale_rounded(int16_t raw, int32_t units, int32_t lsb)
{
    const int32_t product = (int32_t)raw * units;
    const int32_t half = lsb / 2;

    return (product >= 0) ? ((product + half) / lsb) : ((product - half) / lsb);
}

/* Implements: SRS-MPU-008, SRS-MPU-009 */
void mpu6500_decode(const uint8_t data[MPU6500_DATA_LEN], mpu6500_raw_t *raw)
{
    raw->accel_x = be16_signed(data[MPU6500_IDX_ACCEL_X], data[MPU6500_IDX_ACCEL_X + 1U]);
    raw->accel_y = be16_signed(data[MPU6500_IDX_ACCEL_Y], data[MPU6500_IDX_ACCEL_Y + 1U]);
    raw->accel_z = be16_signed(data[MPU6500_IDX_ACCEL_Z], data[MPU6500_IDX_ACCEL_Z + 1U]);
    raw->gyro_x = be16_signed(data[MPU6500_IDX_GYRO_X], data[MPU6500_IDX_GYRO_X + 1U]);
    raw->gyro_y = be16_signed(data[MPU6500_IDX_GYRO_Y], data[MPU6500_IDX_GYRO_Y + 1U]);
    raw->gyro_z = be16_signed(data[MPU6500_IDX_GYRO_Z], data[MPU6500_IDX_GYRO_Z + 1U]);
}

/* Implements: SRS-MPU-010 */
bool mpu6500_to_units(const mpu6500_raw_t *raw, mpu6500_accel_range_t accel_range, mpu6500_gyro_range_t gyro_range,
                      mpu6500_sample_t *sample)
{
    bool valid = true;
    int32_t accel_lsb = 0;
    int32_t gyro_lsb = 0;

    switch (accel_range) {
        case MPU6500_ACCEL_RANGE_2G:
            accel_lsb = ACCEL_LSB_PER_G_2G;
            break;
        case MPU6500_ACCEL_RANGE_4G:
            accel_lsb = ACCEL_LSB_PER_G_4G;
            break;
        case MPU6500_ACCEL_RANGE_8G:
            accel_lsb = ACCEL_LSB_PER_G_8G;
            break;
        case MPU6500_ACCEL_RANGE_16G:
            accel_lsb = ACCEL_LSB_PER_G_16G;
            break;
        default:
            valid = false;
            break;
    }

    switch (gyro_range) {
        case MPU6500_GYRO_RANGE_250DPS:
            gyro_lsb = GYRO_LSB_PER_10DPS_250;
            break;
        case MPU6500_GYRO_RANGE_500DPS:
            gyro_lsb = GYRO_LSB_PER_10DPS_500;
            break;
        case MPU6500_GYRO_RANGE_1000DPS:
            gyro_lsb = GYRO_LSB_PER_10DPS_1000;
            break;
        case MPU6500_GYRO_RANGE_2000DPS:
            gyro_lsb = GYRO_LSB_PER_10DPS_2000;
            break;
        default:
            valid = false;
            break;
    }

    if (valid) {
        sample->accel_x_mg = scale_rounded(raw->accel_x, ACCEL_UNITS_PER_G, accel_lsb);
        sample->accel_y_mg = scale_rounded(raw->accel_y, ACCEL_UNITS_PER_G, accel_lsb);
        sample->accel_z_mg = scale_rounded(raw->accel_z, ACCEL_UNITS_PER_G, accel_lsb);
        sample->gyro_x_centi_dps = scale_rounded(raw->gyro_x, GYRO_UNITS_PER_10DPS, gyro_lsb);
        sample->gyro_y_centi_dps = scale_rounded(raw->gyro_y, GYRO_UNITS_PER_10DPS, gyro_lsb);
        sample->gyro_z_centi_dps = scale_rounded(raw->gyro_z, GYRO_UNITS_PER_10DPS, gyro_lsb);
    }

    return valid;
}
