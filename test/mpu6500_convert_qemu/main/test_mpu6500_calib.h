/**
 * @file test_mpu6500_calib.h
 * @brief Entry point of the gyroscope calibration tests, called by app_main() in test_mpu6500_convert.c.
 */
#ifndef TEST_MPU6500_CALIB_H
#define TEST_MPU6500_CALIB_H

/** @brief Run all calibration tests. Call between UNITY_BEGIN() and UNITY_END(). */
void run_mpu6500_calib_tests(void);

#endif /* TEST_MPU6500_CALIB_H */
