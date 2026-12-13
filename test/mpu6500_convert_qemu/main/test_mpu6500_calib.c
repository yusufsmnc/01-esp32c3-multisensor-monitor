/**
 * @file test_mpu6500_calib.c
 * @brief Unity tests for the gyroscope zero calibration (mpu6500_calib.c), run in QEMU (esp32c3).
 *
 * The expected averages are simple enough to check by hand; each one is explained at its test.
 */
#include "test_mpu6500_calib.h"

#include <stdbool.h>
#include <stdint.h>

#include "mpu6500_calib.h"
#include "unity.h"

/* Accepts everything: for tests that look only at the average. */
static const mpu6500_gyro_calib_limits_t s_no_limits = {.max_spread = 65535, .max_offset = 32768};

static void add(mpu6500_gyro_calib_t *calib, int16_t x, int16_t y, int16_t z)
{
    /* Acceleration values that must not be used. */
    const mpu6500_raw_t raw = {
        .accel_x = 1111, .accel_y = 2222, .accel_z = 3333, .gyro_x = x, .gyro_y = y, .gyro_z = z};

    mpu6500_gyro_calib_add(calib, &raw);
}

/* Puts value on one axis (two samples: low, high) and 0 on the others, and returns the result of finish. */
static bool finish_one_axis(uint32_t axis, int16_t low, int16_t high, const mpu6500_gyro_calib_limits_t *limits)
{
    mpu6500_gyro_calib_t calib;
    mpu6500_gyro_offset_t offset = {.axis = {7, 8, 9}};

    mpu6500_gyro_calib_start(&calib);
    add(&calib, (axis == 0U) ? low : 0, (axis == 1U) ? low : 0, (axis == 2U) ? low : 0);
    add(&calib, (axis == 0U) ? high : 0, (axis == 1U) ? high : 0, (axis == 2U) ? high : 0);

    const bool ok = mpu6500_gyro_calib_finish(&calib, limits, &offset);

    if (!ok) {
        /* Rejected: the previous offsets stay. */
        TEST_ASSERT_EQUAL_INT16(7, offset.axis[0]);
        TEST_ASSERT_EQUAL_INT16(8, offset.axis[1]);
        TEST_ASSERT_EQUAL_INT16(9, offset.axis[2]);
    }
    return ok;
}

/* X: 300 / 3 = 100. Y: -300 / 3 = -100. Z: 840 / 3 = 280, the order of magnitude seen on the board. */
/* Verifies: SRS-MPU-013 */
static void test_average_per_axis(void)
{
    mpu6500_gyro_calib_t calib;
    mpu6500_gyro_offset_t offset = {0};

    mpu6500_gyro_calib_start(&calib);
    add(&calib, 90, -110, 270);
    add(&calib, 100, -100, 280);
    add(&calib, 110, -90, 290);

    TEST_ASSERT_TRUE(mpu6500_gyro_calib_finish(&calib, &s_no_limits, &offset));
    TEST_ASSERT_EQUAL_INT16(100, offset.axis[0]);
    TEST_ASSERT_EQUAL_INT16(-100, offset.axis[1]);
    TEST_ASSERT_EQUAL_INT16(280, offset.axis[2]);
}

/* Four samples. X: 10 / 4 = 2.5 -> 3. Y: -10 / 4 = -2.5 -> -3. Z: 9 / 4 = 2.25 -> 2. */
/* Verifies: SRS-MPU-013 */
static void test_average_is_rounded_to_nearest(void)
{
    mpu6500_gyro_calib_t calib;
    mpu6500_gyro_offset_t offset = {0};

    mpu6500_gyro_calib_start(&calib);
    add(&calib, 2, -2, 2);
    add(&calib, 2, -2, 2);
    add(&calib, 3, -3, 2);
    add(&calib, 3, -3, 3);

    TEST_ASSERT_TRUE(mpu6500_gyro_calib_finish(&calib, &s_no_limits, &offset));
    TEST_ASSERT_EQUAL_INT16(3, offset.axis[0]);
    TEST_ASSERT_EQUAL_INT16(-3, offset.axis[1]);
    TEST_ASSERT_EQUAL_INT16(2, offset.axis[2]);
}

/* 70 000 samples at the range ends: the sums exceed int32_t (70 000 * 32768 = 2 293 760 000). */
/* Verifies: SRS-MPU-013 */
static void test_many_extreme_samples_do_not_overflow(void)
{
    mpu6500_gyro_calib_t calib;
    mpu6500_gyro_offset_t offset = {0};

    mpu6500_gyro_calib_start(&calib);
    for (uint32_t i = 0U; i < 70000U; i++) {
        add(&calib, INT16_MIN, INT16_MAX, 0);
    }

    TEST_ASSERT_TRUE(mpu6500_gyro_calib_finish(&calib, &s_no_limits, &offset));
    TEST_ASSERT_EQUAL_INT16(INT16_MIN, offset.axis[0]);
    TEST_ASSERT_EQUAL_INT16(INT16_MAX, offset.axis[1]);
    TEST_ASSERT_EQUAL_INT16(0, offset.axis[2]);
}

/* Spread 20 is accepted at a limit of 20, spread 21 is not; on every axis. The average stays near 0. */
/* Verifies: SRS-MPU-014 */
static void test_spread_limit(void)
{
    const mpu6500_gyro_calib_limits_t limits = {.max_spread = 20, .max_offset = 1000};

    for (uint32_t axis = 0U; axis < MPU6500_GYRO_AXES; axis++) {
        TEST_ASSERT_TRUE(finish_one_axis(axis, -10, 10, &limits));
        TEST_ASSERT_FALSE(finish_one_axis(axis, -10, 11, &limits));
        TEST_ASSERT_FALSE(finish_one_axis(axis, INT16_MIN, INT16_MAX, &limits));
    }
}

/* Average 500 is accepted at a limit of 500, 501 is not; both signs, every axis. The spread is 0. */
/* Verifies: SRS-MPU-014 */
static void test_offset_limit(void)
{
    const mpu6500_gyro_calib_limits_t limits = {.max_spread = 20, .max_offset = 500};

    for (uint32_t axis = 0U; axis < MPU6500_GYRO_AXES; axis++) {
        TEST_ASSERT_TRUE(finish_one_axis(axis, 500, 500, &limits));
        TEST_ASSERT_TRUE(finish_one_axis(axis, -500, -500, &limits));
        TEST_ASSERT_FALSE(finish_one_axis(axis, 501, 501, &limits));
        TEST_ASSERT_FALSE(finish_one_axis(axis, -501, -501, &limits));
        TEST_ASSERT_FALSE(finish_one_axis(axis, INT16_MIN, INT16_MIN, &limits));
    }
}

/* 1 and 20 deg/s at 32.8 counts per deg/s are 32.8 and 656 counts. Different values: exchanged limits would show. */
/* Verifies: SRS-MPU-014 */
static void test_make_limits(void)
{
    mpu6500_gyro_calib_limits_t limits = {.max_spread = 7, .max_offset = 8};

    TEST_ASSERT_FALSE(mpu6500_gyro_calib_make_limits(-1, 2000, MPU6500_GYRO_RANGE_1000DPS, &limits));
    TEST_ASSERT_FALSE(mpu6500_gyro_calib_make_limits(100, -1, MPU6500_GYRO_RANGE_1000DPS, &limits));
    TEST_ASSERT_EQUAL_INT32(7, limits.max_spread);
    TEST_ASSERT_EQUAL_INT32(8, limits.max_offset);

    TEST_ASSERT_TRUE(mpu6500_gyro_calib_make_limits(100, 2000, MPU6500_GYRO_RANGE_1000DPS, &limits));
    TEST_ASSERT_EQUAL_INT32(33, limits.max_spread);
    TEST_ASSERT_EQUAL_INT32(656, limits.max_offset);
}

/* Without samples there is no average; a new start must also forget the samples of an earlier run. */
/* Verifies: SRS-MPU-013, SRS-MPU-014 */
static void test_start_clears_and_no_samples_is_rejected(void)
{
    const mpu6500_gyro_calib_limits_t limits = {.max_spread = 20, .max_offset = 500};
    mpu6500_gyro_calib_t calib;
    mpu6500_gyro_offset_t offset = {.axis = {7, 8, 9}};

    mpu6500_gyro_calib_start(&calib);
    add(&calib, 5000, -5000, 5000);
    mpu6500_gyro_calib_start(&calib);

    TEST_ASSERT_FALSE(mpu6500_gyro_calib_finish(&calib, &limits, &offset));
    TEST_ASSERT_EQUAL_INT16(7, offset.axis[0]);

    add(&calib, 10, 20, 30);
    TEST_ASSERT_TRUE(mpu6500_gyro_calib_finish(&calib, &limits, &offset));
    TEST_ASSERT_EQUAL_INT16(10, offset.axis[0]);
    TEST_ASSERT_EQUAL_INT16(20, offset.axis[1]);
    TEST_ASSERT_EQUAL_INT16(30, offset.axis[2]);
}

void run_mpu6500_calib_tests(void)
{
    RUN_TEST(test_average_per_axis);
    RUN_TEST(test_average_is_rounded_to_nearest);
    RUN_TEST(test_many_extreme_samples_do_not_overflow);
    RUN_TEST(test_spread_limit);
    RUN_TEST(test_offset_limit);
    RUN_TEST(test_make_limits);
    RUN_TEST(test_start_clears_and_no_samples_is_rejected);
}
