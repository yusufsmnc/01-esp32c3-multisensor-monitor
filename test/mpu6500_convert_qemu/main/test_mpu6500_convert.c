/**
 * @file test_mpu6500_convert.c
 * @brief Unity tests for mpu6500_decode(), mpu6500_to_units() and mpu6500_convert(), run in QEMU (esp32c3).
 *
 * Expected values are NOT taken from the firmware: they were computed in Python with exact fractions from the
 * sensitivities in PS-MPU-6500A rev. 1.1 (3.1, 3.2): counts / sensitivity * 1000 (mg) or * 100 (0.01 deg/s), rounded
 * half away from zero. The exhaustive test needs no expected values: it checks the definition of "nearest".
 */
#include <stdbool.h>
#include <stdint.h>

#include "mpu6500.h"
#include "mpu6500_convert.h"
#include "test_mpu6500_calib.h"
#include "unity.h"

#define RANGE_COUNT (4U)

static const mpu6500_accel_range_t s_accel_ranges[RANGE_COUNT] = {MPU6500_ACCEL_RANGE_2G, MPU6500_ACCEL_RANGE_4G,
                                                                  MPU6500_ACCEL_RANGE_8G, MPU6500_ACCEL_RANGE_16G};
static const mpu6500_gyro_range_t s_gyro_ranges[RANGE_COUNT] = {MPU6500_GYRO_RANGE_250DPS, MPU6500_GYRO_RANGE_500DPS,
                                                                MPU6500_GYRO_RANGE_1000DPS, MPU6500_GYRO_RANGE_2000DPS};

static const mpu6500_gyro_offset_t s_no_offset = {0};

/* Unity calls these around every test; nothing to prepare yet. */
void setUp(void)
{
}
void tearDown(void)
{
}

/* Converts one count value on the X axes with both ranges given by index. */
static mpu6500_sample_t convert_x(int16_t accel, int16_t gyro, uint32_t range_idx)
{
    const mpu6500_raw_t raw = {.accel_x = accel, .gyro_x = gyro};
    mpu6500_sample_t sample = {0};

    TEST_ASSERT_TRUE(
        mpu6500_to_units(&raw, s_accel_ranges[range_idx], s_gyro_ranges[range_idx], &s_no_offset, &sample));
    return sample;
}

/* 0x0000, 0x7FFF, 0x8000 and 0xFFFF: zero, largest, smallest value and -1. 0x0102 and 0x1234 show the byte order. */
/* Verifies: SRS-MPU-009 */
static void test_decode_sign_and_byte_order(void)
{
    const uint8_t data[MPU6500_DATA_LEN] = {0x00, 0x00, 0x7F, 0xFF, 0x80, 0x00, 0xAA,
                                            0x55, 0xFF, 0xFF, 0x01, 0x02, 0x12, 0x34};
    mpu6500_raw_t raw = {0};

    mpu6500_decode(data, &raw);

    TEST_ASSERT_EQUAL_INT16(0, raw.accel_x);
    TEST_ASSERT_EQUAL_INT16(32767, raw.accel_y);
    TEST_ASSERT_EQUAL_INT16(-32768, raw.accel_z);
    /* Bytes 6 and 7 (0xAA55, temperature) must not appear in any axis. */
    TEST_ASSERT_EQUAL_INT16(-1, raw.gyro_x);
    TEST_ASSERT_EQUAL_INT16(258, raw.gyro_y);
    TEST_ASSERT_EQUAL_INT16(4660, raw.gyro_z);
}

/* Verifies: SRS-MPU-010 */
static void test_zero_counts_give_zero(void)
{
    for (uint32_t i = 0U; i < RANGE_COUNT; i++) {
        const mpu6500_sample_t sample = convert_x(0, 0, i);

        TEST_ASSERT_EQUAL_INT32(0, sample.accel_x_mg);
        TEST_ASSERT_EQUAL_INT32(0, sample.gyro_x_centi_dps);
    }
}

/* Verifies: SRS-MPU-010 */
static void test_range_ends_match_reference(void)
{
    static const int32_t accel_max[RANGE_COUNT] = {2000, 4000, 8000, 16000};
    static const int32_t gyro_max[RANGE_COUNT] = {25013, 50026, 99899, 199799};
    static const int32_t gyro_min[RANGE_COUNT] = {-25014, -50027, -99902, -199805};

    for (uint32_t i = 0U; i < RANGE_COUNT; i++) {
        const mpu6500_sample_t max = convert_x(INT16_MAX, INT16_MAX, i);
        const mpu6500_sample_t min = convert_x(INT16_MIN, INT16_MIN, i);

        TEST_ASSERT_EQUAL_INT32(accel_max[i], max.accel_x_mg);
        TEST_ASSERT_EQUAL_INT32(-accel_max[i], min.accel_x_mg);
        TEST_ASSERT_EQUAL_INT32(gyro_max[i], max.gyro_x_centi_dps);
        TEST_ASSERT_EQUAL_INT32(gyro_min[i], min.gyro_x_centi_dps);
    }
}

/* 1/16 g is exactly 62.5 mg in every range: a tie, which must round away from zero on both sides. One count less is
 * below the tie. The gyroscope has no ties (the reduced divisors 131, 41 are odd); 280 counts is 427.48 at 500 deg/s
 * and 853.66 at 1000 deg/s, so one value rounds down and one up. */
/* Verifies: SRS-MPU-010 */
static void test_rounding_is_nearest_and_symmetric(void)
{
    static const int16_t tie[RANGE_COUNT] = {1024, 512, 256, 128};
    static const int32_t gyro_280[RANGE_COUNT] = {214, 427, 854, 1707};

    for (uint32_t i = 0U; i < RANGE_COUNT; i++) {
        const mpu6500_sample_t pos = convert_x(tie[i], 280, i);
        const mpu6500_sample_t neg = convert_x((int16_t)-tie[i], -280, i);

        TEST_ASSERT_EQUAL_INT32(63, pos.accel_x_mg);
        TEST_ASSERT_EQUAL_INT32(-63, neg.accel_x_mg);
        TEST_ASSERT_EQUAL_INT32(gyro_280[i], pos.gyro_x_centi_dps);
        TEST_ASSERT_EQUAL_INT32(-gyro_280[i], neg.gyro_x_centi_dps);
        TEST_ASSERT_EQUAL_INT32(62, convert_x((int16_t)(tie[i] - 1), 0, i).accel_x_mg);
    }
}

/* A different value on every axis: a swapped or repeated axis would show. 4096 counts = 1 g at 8 g, 328 counts =
 * 10 deg/s at 1000 deg/s. */
/* Verifies: SRS-MPU-010 */
static void test_each_axis_is_converted_separately(void)
{
    const mpu6500_raw_t raw = {
        .accel_x = 4096, .accel_y = -8192, .accel_z = 12288, .gyro_x = 328, .gyro_y = -656, .gyro_z = 984};
    mpu6500_sample_t sample = {0};

    TEST_ASSERT_TRUE(mpu6500_to_units(&raw, MPU6500_ACCEL_RANGE_8G, MPU6500_GYRO_RANGE_1000DPS, &s_no_offset, &sample));

    TEST_ASSERT_EQUAL_INT32(1000, sample.accel_x_mg);
    TEST_ASSERT_EQUAL_INT32(-2000, sample.accel_y_mg);
    TEST_ASSERT_EQUAL_INT32(3000, sample.accel_z_mg);
    TEST_ASSERT_EQUAL_INT32(1000, sample.gyro_x_centi_dps);
    TEST_ASSERT_EQUAL_INT32(-2000, sample.gyro_y_centi_dps);
    TEST_ASSERT_EQUAL_INT32(3000, sample.gyro_z_centi_dps);
}

/* True if result is an integer nearest to raw * 1000 / lsb, i.e. at most half a unit away. */
static bool is_nearest(int32_t raw, int32_t lsb, int32_t result)
{
    const int32_t error = (result * lsb) - (raw * 1000);

    return ((2 * error) <= lsb) && ((2 * error) >= -lsb);
}

/* Every 16-bit input in every range. Counts failures instead of asserting 500 000 times. */
/* Verifies: SRS-MPU-010 */
static void test_every_input_is_rounded_to_nearest(void)
{
    static const int32_t accel_lsb[RANGE_COUNT] = {16384, 8192, 4096, 2048};      /* LSB/g */
    static const int32_t gyro_lsb_per_10dps[RANGE_COUNT] = {1310, 655, 328, 164}; /* 10 x LSB/(deg/s) */
    uint32_t checked = 0U;
    uint32_t failures = 0U;

    for (uint32_t i = 0U; i < RANGE_COUNT; i++) {
        for (int32_t counts = INT16_MIN; counts <= INT16_MAX; counts++) {
            const mpu6500_raw_t raw = {.accel_x = (int16_t)counts, .gyro_x = (int16_t)counts};
            mpu6500_sample_t sample = {0};
            const bool ok = mpu6500_to_units(&raw, s_accel_ranges[i], s_gyro_ranges[i], &s_no_offset, &sample);

            if ((!ok) || (!is_nearest(counts, accel_lsb[i], sample.accel_x_mg)) ||
                (!is_nearest(counts, gyro_lsb_per_10dps[i], sample.gyro_x_centi_dps))) {
                failures++;
            }
            checked++;
        }
    }

    TEST_ASSERT_EQUAL_UINT32(4U * 65536U, checked);
    TEST_ASSERT_EQUAL_UINT32(0U, failures);
}

/* An unknown range must be rejected and must not touch the output. */
/* Verifies: SRS-MPU-010 */
static void test_unknown_range_is_rejected(void)
{
    const mpu6500_raw_t raw = {.accel_x = 4096, .gyro_x = 328};
    mpu6500_sample_t sample = {.accel_x_mg = 11, .gyro_x_centi_dps = 22};

    TEST_ASSERT_FALSE(
        mpu6500_to_units(&raw, (mpu6500_accel_range_t)4, MPU6500_GYRO_RANGE_250DPS, &s_no_offset, &sample));
    TEST_ASSERT_FALSE(mpu6500_to_units(&raw, MPU6500_ACCEL_RANGE_2G, (mpu6500_gyro_range_t)4, &s_no_offset, &sample));
    TEST_ASSERT_EQUAL_INT32(11, sample.accel_x_mg);
    TEST_ASSERT_EQUAL_INT32(22, sample.gyro_x_centi_dps);
}

/* All 16 combinations of the two ranges: the other tests use the same index for both, so they would not notice the
 * ranges being mixed up. 4096 counts = 0.25 g at 2 g; 3280 counts = 100 deg/s at 1000 deg/s. */
/* Verifies: SRS-MPU-010 */
static void test_ranges_are_independent(void)
{
    static const int32_t accel_mg[RANGE_COUNT] = {250, 500, 1000, 2000};
    static const int32_t gyro_centi_dps[RANGE_COUNT] = {2504, 5008, 10000, 20000};
    const mpu6500_raw_t raw = {.accel_x = 4096, .gyro_x = 3280};

    for (uint32_t a = 0U; a < RANGE_COUNT; a++) {
        for (uint32_t g = 0U; g < RANGE_COUNT; g++) {
            mpu6500_sample_t sample = {0};

            TEST_ASSERT_TRUE(mpu6500_to_units(&raw, s_accel_ranges[a], s_gyro_ranges[g], &s_no_offset, &sample));
            TEST_ASSERT_EQUAL_INT32(accel_mg[a], sample.accel_x_mg);
            TEST_ASSERT_EQUAL_INT32(gyro_centi_dps[g], sample.gyro_x_centi_dps);
        }
    }
}

/* An instance as mpu6500_init() leaves it. mpu6500_convert() only compares the handle with NULL and never uses it, so
 * the address of any object will do. The two ranges have different indices on purpose. */
static mpu6500_t initialised_sensor(void)
{
    static uint32_t s_dummy_device = 0U;
    const mpu6500_t sensor = {.dev = (i2c_master_dev_handle_t)(void *)&s_dummy_device,
                              .accel_range = MPU6500_ACCEL_RANGE_8G,
                              .gyro_range = MPU6500_GYRO_RANGE_2000DPS};

    return sensor;
}

/* Verifies: SRS-MPU-010 */
static void test_convert_uses_ranges_of_the_sensor(void)
{
    const mpu6500_t sensor = initialised_sensor();
    const mpu6500_raw_t raw = {.accel_x = 4096, .gyro_x = 3280};
    mpu6500_sample_t sample = {0};

    TEST_ASSERT_EQUAL(ESP_OK, mpu6500_convert(&sensor, &raw, &sample));
    TEST_ASSERT_EQUAL_INT32(1000, sample.accel_x_mg);
    TEST_ASSERT_EQUAL_INT32(20000, sample.gyro_x_centi_dps);
}

/* Every error must leave the output unchanged. */
/* Verifies: SRS-MPU-006, SRS-MPU-010 */
static void test_convert_rejects_bad_arguments_and_state(void)
{
    const mpu6500_t sensor = initialised_sensor();
    mpu6500_t detached = initialised_sensor();
    mpu6500_t bad_accel = initialised_sensor();
    mpu6500_t bad_gyro = initialised_sensor();
    const mpu6500_raw_t raw = {.accel_x = 4096, .gyro_x = 3280};
    mpu6500_sample_t sample = {.accel_x_mg = 11, .gyro_x_centi_dps = 22};

    detached.dev = NULL;
    bad_accel.accel_range = (mpu6500_accel_range_t)4;
    bad_gyro.gyro_range = (mpu6500_gyro_range_t)4;

    TEST_ASSERT_EQUAL(ESP_ERR_INVALID_ARG, mpu6500_convert(NULL, &raw, &sample));
    TEST_ASSERT_EQUAL(ESP_ERR_INVALID_ARG, mpu6500_convert(&sensor, NULL, &sample));
    TEST_ASSERT_EQUAL(ESP_ERR_INVALID_ARG, mpu6500_convert(&sensor, &raw, NULL));
    TEST_ASSERT_EQUAL(ESP_ERR_INVALID_STATE, mpu6500_convert(&detached, &raw, &sample));
    TEST_ASSERT_EQUAL(ESP_ERR_INVALID_STATE, mpu6500_convert(&bad_accel, &raw, &sample));
    TEST_ASSERT_EQUAL(ESP_ERR_INVALID_STATE, mpu6500_convert(&bad_gyro, &raw, &sample));
    TEST_ASSERT_EQUAL_INT32(11, sample.accel_x_mg);
    TEST_ASSERT_EQUAL_INT32(22, sample.gyro_x_centi_dps);
}

/* Offsets 100, -200, 300 at 1000 deg/s. (428 - 100), (-856 + 200), (1284 - 300) = 328, -656, 984 counts = 10, -20,
 * 30 deg/s. The acceleration must not change. */
/* Verifies: SRS-MPU-015 */
static void test_gyro_offset_is_subtracted(void)
{
    const mpu6500_raw_t raw = {
        .accel_x = 4096, .accel_y = 4096, .accel_z = 4096, .gyro_x = 428, .gyro_y = -856, .gyro_z = 1284};
    mpu6500_t sensor = initialised_sensor();
    mpu6500_sample_t sample = {0};

    sensor.gyro_range = MPU6500_GYRO_RANGE_1000DPS;
    sensor.gyro_offset = (mpu6500_gyro_offset_t){.axis = {100, -200, 300}};

    TEST_ASSERT_EQUAL(ESP_OK, mpu6500_convert(&sensor, &raw, &sample));
    TEST_ASSERT_EQUAL_INT32(1000, sample.gyro_x_centi_dps);
    TEST_ASSERT_EQUAL_INT32(-2000, sample.gyro_y_centi_dps);
    TEST_ASSERT_EQUAL_INT32(3000, sample.gyro_z_centi_dps);
    TEST_ASSERT_EQUAL_INT32(1000, sample.accel_x_mg);
    TEST_ASSERT_EQUAL_INT32(1000, sample.accel_y_mg);
    TEST_ASSERT_EQUAL_INT32(1000, sample.accel_z_mg);
}

/* Largest differences: 32767 + 32768 = 65535 and -32768 - 32767 = -65535 counts. 65535 / 16.4 * 100 = 399603.66. */
/* Verifies: SRS-MPU-015 */
static void test_gyro_offset_does_not_overflow(void)
{
    const mpu6500_raw_t raw = {.gyro_x = INT16_MAX, .gyro_y = INT16_MIN};
    const mpu6500_gyro_offset_t offset = {.axis = {INT16_MIN, INT16_MAX, 0}};
    mpu6500_sample_t sample = {0};

    TEST_ASSERT_TRUE(mpu6500_to_units(&raw, MPU6500_ACCEL_RANGE_8G, MPU6500_GYRO_RANGE_2000DPS, &offset, &sample));
    TEST_ASSERT_EQUAL_INT32(399604, sample.gyro_x_centi_dps);
    TEST_ASSERT_EQUAL_INT32(-399604, sample.gyro_y_centi_dps);
    TEST_ASSERT_EQUAL_INT32(0, sample.gyro_z_centi_dps);
}

/* 1 deg/s = 131, 65.5, 32.8, 16.4 counts, rounded: 131, 66, 33, 16. */
/* Verifies: SRS-MPU-014 */
static void test_limit_in_counts(void)
{
    static const int32_t one_dps[RANGE_COUNT] = {131, 66, 33, 16};
    int32_t counts = 77;

    TEST_ASSERT_FALSE(mpu6500_gyro_to_counts(-1, MPU6500_GYRO_RANGE_250DPS, &counts));
    TEST_ASSERT_FALSE(mpu6500_gyro_to_counts(200001, MPU6500_GYRO_RANGE_250DPS, &counts));
    TEST_ASSERT_FALSE(mpu6500_gyro_to_counts(100, (mpu6500_gyro_range_t)4, &counts));
    TEST_ASSERT_EQUAL_INT32(77, counts);

    for (uint32_t i = 0U; i < RANGE_COUNT; i++) {
        TEST_ASSERT_TRUE(mpu6500_gyro_to_counts(100, s_gyro_ranges[i], &counts));
        TEST_ASSERT_EQUAL_INT32(one_dps[i], counts);
    }
    TEST_ASSERT_TRUE(mpu6500_gyro_to_counts(200000, MPU6500_GYRO_RANGE_250DPS, &counts));
    TEST_ASSERT_EQUAL_INT32(262000, counts);
}

/* Only the checks before the first bus access: the sampling is tested in test/mpu6500_driver_qemu and on the board. */
/* Verifies: SRS-MPU-006 */
static void test_calibrate_rejects_bad_arguments_and_state(void)
{
    const mpu6500_gyro_calib_config_t good = {.samples = 1U, .max_spread_centi_dps = 100, .max_offset_centi_dps = 2000};
    mpu6500_gyro_calib_config_t no_samples = good;
    mpu6500_gyro_calib_config_t bad_spread = good;
    mpu6500_gyro_calib_config_t bad_offset = good;
    mpu6500_t sensor = initialised_sensor();
    mpu6500_t detached = initialised_sensor();

    detached.dev = NULL;
    no_samples.samples = 0U;
    bad_spread.max_spread_centi_dps = -1;
    bad_offset.max_offset_centi_dps = 200001;

    TEST_ASSERT_EQUAL(ESP_ERR_INVALID_ARG, mpu6500_calibrate_gyro(NULL, &good));
    TEST_ASSERT_EQUAL(ESP_ERR_INVALID_ARG, mpu6500_calibrate_gyro(&sensor, NULL));
    TEST_ASSERT_EQUAL(ESP_ERR_INVALID_STATE, mpu6500_calibrate_gyro(&detached, &good));
    TEST_ASSERT_EQUAL(ESP_ERR_INVALID_ARG, mpu6500_calibrate_gyro(&sensor, &no_samples));
    TEST_ASSERT_EQUAL(ESP_ERR_INVALID_ARG, mpu6500_calibrate_gyro(&sensor, &bad_spread));
    TEST_ASSERT_EQUAL(ESP_ERR_INVALID_ARG, mpu6500_calibrate_gyro(&sensor, &bad_offset));
}

/* A new init must not keep the offset of an earlier calibration. NULL as config ends init before any bus access. */
/* Verifies: SRS-MPU-006, SRS-MPU-015 */
static void test_init_clears_gyro_offset(void)
{
    mpu6500_t sensor = initialised_sensor();

    sensor.gyro_offset = (mpu6500_gyro_offset_t){.axis = {100, -200, 300}};

    TEST_ASSERT_EQUAL(ESP_ERR_INVALID_ARG, mpu6500_init(&sensor, NULL));
    TEST_ASSERT_NULL(sensor.dev);
    TEST_ASSERT_EQUAL_INT16(0, sensor.gyro_offset.axis[0]);
    TEST_ASSERT_EQUAL_INT16(0, sensor.gyro_offset.axis[1]);
    TEST_ASSERT_EQUAL_INT16(0, sensor.gyro_offset.axis[2]);
}

void app_main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_decode_sign_and_byte_order);
    RUN_TEST(test_zero_counts_give_zero);
    RUN_TEST(test_range_ends_match_reference);
    RUN_TEST(test_rounding_is_nearest_and_symmetric);
    RUN_TEST(test_each_axis_is_converted_separately);
    RUN_TEST(test_every_input_is_rounded_to_nearest);
    RUN_TEST(test_unknown_range_is_rejected);
    RUN_TEST(test_ranges_are_independent);
    RUN_TEST(test_convert_uses_ranges_of_the_sensor);
    RUN_TEST(test_convert_rejects_bad_arguments_and_state);
    RUN_TEST(test_gyro_offset_is_subtracted);
    RUN_TEST(test_gyro_offset_does_not_overflow);
    RUN_TEST(test_limit_in_counts);
    RUN_TEST(test_calibrate_rejects_bad_arguments_and_state);
    RUN_TEST(test_init_clears_gyro_offset);
    run_mpu6500_calib_tests();
    (void)UNITY_END();
}
