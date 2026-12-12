/**
 * @file test_bmp280_compensate.c
 * @brief Unity tests for bmp280_comp_temperature() / bmp280_comp_pressure(), run in QEMU (esp32c3).
 *
 * Expected values are NOT taken from the firmware: they come from the datasheet integer formula
 * (BST-BMP280-DS001 rev. 1.26, section 3.11.3) evaluated in Python with unbounded integers (C-style truncating
 * division), so they are free of the int32 overflow the datasheet code can hit. For the board sample they also
 * agree with the datasheet double formula (appendix 8.1, pc_tools/bmp280_crosscheck.py) within 0.004 degC / 0.04 Pa.
 *
 * The former run-time check "result > UINT32_MAX" was unreachable without int64 overflow (ADR-016); it is replaced
 * by overflow guards (tested below) and a _Static_assert on the result bound (ADR-017).
 */
#include <stdint.h>

#include "bmp280_compensate.h"
#include "unity.h"

/* Calibration read from the project's BMP280 on 2026-12-03 (log "bmp280: init: calib ..."). */
static const bmp280_calib_t s_board_calib = {
    .dig_t1 = 28500U,
    .dig_t2 = 26201,
    .dig_t3 = 50,
    .dig_p1 = 36753U,
    .dig_p2 = -10581,
    .dig_p3 = 3024,
    .dig_p4 = 7781,
    .dig_p5 = -100,
    .dig_p6 = -7,
    .dig_p7 = 15500,
    .dig_p8 = -14600,
    .dig_p9 = 6000,
};

/* Raw sample read on the same board on 2026-12-02 (log "raw adc_t=533904 adc_p=397344"). */
#define BOARD_ADC_T ((int32_t)533904)
#define BOARD_ADC_P ((int32_t)397344)

/* Reference results (see file header). */
#define EXPECTED_T_FINE       ((int32_t)124599)
#define EXPECTED_TEMP_CENTI_C ((int32_t)2434)       /* 24.34 degC */
#define EXPECTED_PRESS_Q24_8  ((uint32_t)22873965U) /* 89351.43 Pa */

/* Raw values are 20-bit (datasheet 3.9): 0..0xFFFFF. */
#define ADC_MIN ((int32_t)0)
#define ADC_MAX ((int32_t)0xFFFFF)

/* Unity calls these around every test; nothing to prepare yet. */
void setUp(void)
{
}
void tearDown(void)
{
}

/* Verifies: SRS-BMP-010, SRS-BMP-011 */
static void test_board_sample_matches_datasheet_integer_reference(void)
{
    int32_t t_fine = 0;
    const int32_t temp = bmp280_comp_temperature(&s_board_calib, BOARD_ADC_T, &t_fine);

    TEST_ASSERT_EQUAL_INT32(EXPECTED_T_FINE, t_fine);
    TEST_ASSERT_EQUAL_INT32(EXPECTED_TEMP_CENTI_C, temp);
    TEST_ASSERT_EQUAL_UINT32(EXPECTED_PRESS_Q24_8, bmp280_comp_pressure(&s_board_calib, BOARD_ADC_P, t_fine));
}

/*
 * Both ends of the raw range. Not physical temperatures (-142 / +185 degC): the point is the arithmetic.
 * adc_t = 0 makes var1 negative, so the negative branch of the arithmetic-shift helper is exercised.
 */
/* Verifies: SRS-BMP-010 */
static void test_temperature_raw_range_ends_match_reference(void)
{
    int32_t t_fine = 0;

    TEST_ASSERT_EQUAL_INT32(-14231, bmp280_comp_temperature(&s_board_calib, ADC_MIN, &t_fine));
    TEST_ASSERT_EQUAL_INT32(-728623, t_fine);

    TEST_ASSERT_EQUAL_INT32(18528, bmp280_comp_temperature(&s_board_calib, ADC_MAX, &t_fine));
    TEST_ASSERT_EQUAL_INT32(948645, t_fine);
}

/*
 * Worst-case calibration for the datasheet's int32 temperature code (notes: hata-hikayeleri H16, ADR-015):
 * dig_T1 = 0, dig_T2 = dig_T3 = 32767, adc_t = 0xFFFFF. There, (131071 - 2 * T1) * T2 = 4 294 803 457 and
 * ((adc_t >> 4) - T1)^2 = 4 294 836 225, both above INT32_MAX: signed overflow (undefined behaviour) in the
 * int32 version. The int64 intermediates must give the exact reference result.
 */
/* Verifies: SRS-BMP-010 */
static void test_temperature_worst_case_calibration_does_not_overflow(void)
{
    bmp280_calib_t calib = s_board_calib;
    calib.dig_t1 = 0U;
    calib.dig_t2 = 32767;
    calib.dig_t3 = 32767;
    int32_t t_fine = 0;

    TEST_ASSERT_EQUAL_INT32(81916, bmp280_comp_temperature(&calib, ADC_MAX, &t_fine));
    TEST_ASSERT_EQUAL_INT32(4194096, t_fine);
}

/* adc_p = 0 gives the largest pressure for this calibration (about 157 900 Pa); it still fits in uint32_t. */
/* Verifies: SRS-BMP-011 */
static void test_pressure_raw_min_matches_reference(void)
{
    TEST_ASSERT_EQUAL_UINT32(40416230U, bmp280_comp_pressure(&s_board_calib, ADC_MIN, EXPECTED_T_FINE));
}

/* adc_p = 0xFFFFF drives the unchecked result negative (reference: -4 996 181): must return 0, not a wrapped value. */
/* Verifies: SRS-BMP-011 */
static void test_pressure_negative_result_returns_zero(void)
{
    TEST_ASSERT_EQUAL_UINT32(0U, bmp280_comp_pressure(&s_board_calib, ADC_MAX, EXPECTED_T_FINE));
}

/* dig_P1 = 0 makes the divisor 0 (only possible with corrupted calibration): must return 0, no division. */
/* Verifies: SRS-BMP-011 */
static void test_pressure_zero_divisor_returns_zero(void)
{
    bmp280_calib_t calib = s_board_calib;
    calib.dig_p1 = 0U;

    TEST_ASSERT_EQUAL_UINT32(0U, bmp280_comp_pressure(&calib, BOARD_ADC_P, EXPECTED_T_FINE));
}

/*
 * Overflow guards of bmp280_comp_pressure() (ADR-017). Each input was chosen with a Python model of the guarded
 * algorithm so that it is stopped by the named guard and by no earlier one. Without the guard each case is signed
 * int64 overflow (undefined behaviour), so a plausible-looking value could come out.
 */
#define T_FINE_MIN ((int32_t)-4194224) /* smallest t_fine bmp280_comp_temperature() can produce */

/* Guard 1: ((1 << 47) + var1) * dig_P1 > INT64_MAX. */
/* Verifies: SRS-BMP-011 */
static void test_pressure_guard_p1_product_overflow_returns_zero(void)
{
    bmp280_calib_t calib = s_board_calib;
    calib.dig_p1 = 65535U;
    calib.dig_p3 = 32767;

    TEST_ASSERT_EQUAL_UINT32(0U, bmp280_comp_pressure(&calib, BOARD_ADC_P, T_FINE_MIN));
}

/* Guard 2: ((p << 31) - var2) * 3125 > INT64_MAX (var2 strongly negative through dig_P6). */
/* Verifies: SRS-BMP-011 */
static void test_pressure_guard_numerator_overflow_returns_zero(void)
{
    bmp280_calib_t calib = s_board_calib;
    calib.dig_p2 = 0;
    calib.dig_p3 = 0;
    calib.dig_p6 = -32768;

    TEST_ASSERT_EQUAL_UINT32(0U, bmp280_comp_pressure(&calib, ADC_MIN, T_FINE_MIN));
}

/* Guard 3: tiny divisor (dig_P1 = 1) makes |p| >= 2^37 after the division. */
/* Verifies: SRS-BMP-011 */
static void test_pressure_guard_quotient_limit_returns_zero(void)
{
    bmp280_calib_t calib = s_board_calib;
    calib.dig_p1 = 1U;

    TEST_ASSERT_EQUAL_UINT32(0U, bmp280_comp_pressure(&calib, ADC_MIN, EXPECTED_T_FINE));
}

void app_main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_board_sample_matches_datasheet_integer_reference);
    RUN_TEST(test_temperature_raw_range_ends_match_reference);
    RUN_TEST(test_temperature_worst_case_calibration_does_not_overflow);
    RUN_TEST(test_pressure_raw_min_matches_reference);
    RUN_TEST(test_pressure_negative_result_returns_zero);
    RUN_TEST(test_pressure_zero_divisor_returns_zero);
    RUN_TEST(test_pressure_guard_p1_product_overflow_returns_zero);
    RUN_TEST(test_pressure_guard_numerator_overflow_returns_zero);
    RUN_TEST(test_pressure_guard_quotient_limit_returns_zero);
    (void)UNITY_END();
}
