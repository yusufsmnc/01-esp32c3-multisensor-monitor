/**
 * @file bmp280_compensate.c
 * @brief BMP280 fixed-point compensation (Step 5, task 3c). See bmp280_compensate.h.
 *
 * The datasheet code (3.11.3) shifts signed values: ">>" on values that can be negative (implementation-defined,
 * C11 6.5.7p5) and "<<" on values that can be negative (undefined behaviour, C11 6.5.7p4, CERT INT34-C). MISRA C
 * Rule 10.1 forbids shifting essentially signed operands at all. The helpers below give the same results as the
 * datasheet code on an arithmetic-shift compiler, using only unsigned shifts:
 *   datasheet "x >> n"  ->  asr32(x, n) / asr64(x, n)   (rounds toward minus infinity, like an arithmetic shift)
 *   datasheet "x << n"  ->  lsl64(x, n)                 (multiplication by 2^n, defined for negative x)
 * Division "/" stays as in the datasheet (C rounds toward zero; the reference code does the same).
 *
 * Implements: SRS-NFR-001, SRS-NFR-002 (whole file)
 */
#include "bmp280_compensate.h"

#include <stdbool.h>

/*
 * Pressure overflow guards (ADR-017). Worst-case analysis over the full input range (16-bit calibration, 20-bit adc_P,
 * t_fine as bmp280_comp_temperature() can produce it): two products of the datasheet code exceed INT64_MAX,
 * ((1 << 47) + var1) * dig_P1 (up to 2.0e20) and ((p << 31) - var2) * 3125 (up to 2.0e21), and after the division p
 * is unbounded, so dig_P9 * (p >> 13)^2 and dig_P8 * p can overflow too. All other intermediates stay below
 * 0.07 * INT64_MAX. The first two products use mul_s64_checked(); the quotient is limited to |p| < 2^37, so that
 * |dig_P9| * (p >> 13)^2 <= 2^15 * 2^48 = 2^63 (the only value reaching 2^63 is -2^63, which still fits).
 * Valid readings are far inside: p is about 2.3e7 at 893 hPa.
 */
#define PRESS_P_ABS_LIMIT ((int64_t)137438953472) /* 2^37 */

/* INT64_MIN, derived from INT64_MAX. The toolchain defines INT64_MIN via the compiler-internal __INT64_MAX__;
 * Cppcheck's MISRA addon then reports an unsigned constant (Rule 7.2, CI 2026-12-03) for the same value. */
#define S64_MIN ((-INT64_MAX) - 1)

/*
 * With |p| < 2^37 the final result is at most (2^37 + 2^38 + 2^33) / 2^8 + 32767 * 16 = 1 644 691 440, below
 * UINT32_MAX, so no run-time upper-range check is needed (it would be unreachable code, MISRA C Rule 2.1).
 * This assertion keeps that proof valid if the limit is ever changed. Divisions instead of shifts: MISRA C Rule 10.1.
 */
_Static_assert((((PRESS_P_ABS_LIMIT + ((((PRESS_P_ABS_LIMIT / 8192) * (PRESS_P_ABS_LIMIT / 8192)) / 33554432) * 32768) +
                  ((32768 * PRESS_P_ABS_LIMIT) / 524288)) /
                 256) +
                (32767 * 16)) <= (int64_t)UINT32_MAX,
               "BMP280 pressure limit no longer guarantees a result <= UINT32_MAX");

/**
 * @brief Arithmetic shift right of a signed 32-bit value: floor(value / 2^shift).
 * @param shift 0..31.
 */
static int32_t asr32(int32_t value, uint32_t shift)
{
    int32_t result;
    if (value >= 0) {
        const uint32_t magnitude = (uint32_t)value;
        const uint32_t quotient = magnitude >> shift;
        result = (int32_t)quotient;
    } else {
        /* floor(v / 2^n) = -1 - floor((-v - 1) / 2^n) for v < 0. -(v + 1) never overflows, also for INT32_MIN. */
        const int32_t negated = -(value + 1);
        const uint32_t magnitude = (uint32_t)negated;
        const uint32_t quotient = magnitude >> shift;
        result = -1 - (int32_t)quotient;
    }
    return result;
}

/**
 * @brief Arithmetic shift right of a signed 64-bit value: floor(value / 2^shift).
 * @param shift 0..63.
 */
static int64_t asr64(int64_t value, uint32_t shift)
{
    int64_t result;
    if (value >= 0) {
        const uint64_t magnitude = (uint64_t)value;
        const uint64_t quotient = magnitude >> shift;
        result = (int64_t)quotient;
    } else {
        const int64_t negated = -(value + 1);
        const uint64_t magnitude = (uint64_t)negated;
        const uint64_t quotient = magnitude >> shift;
        result = -1 - (int64_t)quotient;
    }
    return result;
}

/**
 * @brief value * 2^shift for a signed 64-bit value (the datasheet's "value << shift").
 * @param shift 0..62. The caller guarantees that the product fits in int64_t.
 */
static int64_t lsl64(int64_t value, uint32_t shift)
{
    const uint64_t factor_u = 1ULL << shift;
    const int64_t factor = (int64_t)factor_u;
    return value * factor;
}

/**
 * @brief Signed 64-bit multiplication that refuses to overflow (CERT INT32-C, precondition test).
 * @param[out] product a * b; written only when the function returns true.
 * @return true if a * b fits in int64_t, false otherwise (product left unchanged).
 */
static bool mul_s64_checked(int64_t a, int64_t b, int64_t *product)
{
    bool fits;
    if (a > 0) {
        fits = (b > 0) ? (a <= (INT64_MAX / b)) : (b >= (S64_MIN / a));
    } else if (a < 0) {
        fits = (b > 0) ? (a >= (S64_MIN / b)) : (b >= (INT64_MAX / a));
    } else {
        fits = true; /* 0 * b */
    }
    if (fits) {
        *product = a * b;
    }
    return fits;
}

/* Implements: SRS-BMP-010 */
int32_t bmp280_comp_temperature(const bmp280_calib_t *calib, int32_t adc_t, int32_t *t_fine)
{
    /*
     * Intermediates in int64_t, unlike the datasheet's int32 code. With adc_t up to 0xFFFFF and any 16-bit
     * calibration, the int32 products can overflow (undefined behaviour, CERT INT32-C): (131071 - 2 * dig_T1) * dig_T2
     * reaches about 4.3e9 for a small dig_T1 and dig_T2 near 32767, and ((adc_T >> 4) - dig_T1)^2 overflows once the
     * difference exceeds 46340. This part (t1=28500, t2=26201) peaks at 1.94e9, so it fits, but adc_t comes over the
     * bus and the calibration differs per part. In int64_t every product stays below 3.5e10, and where the int32 code
     * does not overflow the results are bit-identical.
     */
    const int64_t adc = (int64_t)adc_t;
    const int64_t t1 = (int64_t)calib->dig_t1;
    const int64_t t2 = (int64_t)calib->dig_t2;
    const int64_t t3 = (int64_t)calib->dig_t3;

    /* var1 = ((((adc_T >> 3) - (dig_T1 << 1))) * dig_T2) >> 11; |var1| <= 131071 * 32768 / 2048 < 2.1e6 */
    const int64_t var1 = asr64((asr64(adc, 3U) - lsl64(t1, 1U)) * t2, 11U);

    /* var2 = (((((adc_T >> 4) - dig_T1) * ((adc_T >> 4) - dig_T1)) >> 12) * dig_T3) >> 14; |var2| < 2.1e6 */
    const int64_t diff = asr64(adc, 4U) - t1;
    const int64_t var2 = asr64(asr64(diff * diff, 12U) * t3, 14U);

    /* |var1 + var2| < 4.2e6: fits in int32_t, and fine * 5 + 128 below stays under 2.1e7. */
    const int64_t fine64 = var1 + var2;
    const int32_t fine = (int32_t)fine64;
    *t_fine = fine;

    /* T = (t_fine * 5 + 128) >> 8, in 0.01 degC */
    return asr32((fine * 5) + 128, 8U);
}

/* Implements: SRS-BMP-011 */
uint32_t bmp280_comp_pressure(const bmp280_calib_t *calib, int32_t adc_p, int32_t t_fine)
{
    uint32_t result = 0U;

    int64_t var1 = (int64_t)t_fine - 128000;
    int64_t var2 = var1 * var1 * (int64_t)calib->dig_p6;
    var2 = var2 + lsl64(var1 * (int64_t)calib->dig_p5, 17U);
    var2 = var2 + lsl64((int64_t)calib->dig_p4, 35U);
    var1 = asr64(var1 * var1 * (int64_t)calib->dig_p3, 8U) + lsl64(var1 * (int64_t)calib->dig_p2, 12U);

    /* Guard 1: ((1 << 47) + var1) * dig_P1 can exceed INT64_MAX (see PRESS_P_ABS_LIMIT). */
    int64_t scaled = 0;
    bool valid = mul_s64_checked(lsl64(1, 47U) + var1, (int64_t)calib->dig_p1, &scaled);
    if (valid) {
        var1 = asr64(scaled, 33U);
        valid = (var1 != 0); /* Divisor 0 only with bad calibration data, as guarded in the datasheet. */
    }

    int64_t p = 0;
    if (valid) {
        /* Guard 2: ((p << 31) - var2) * 3125 can exceed INT64_MAX. 1048576 = 2^20. */
        const int64_t inverted = 1048576 - (int64_t)adc_p;
        int64_t numerator = 0;
        valid = mul_s64_checked(lsl64(inverted, 31U) - var2, 3125, &numerator);
        if (valid) {
            p = numerator / var1;
            /* Guard 3: keeps the products below in range and the result below UINT32_MAX (_Static_assert above). */
            valid = (p > -PRESS_P_ABS_LIMIT) && (p < PRESS_P_ABS_LIMIT);
        }
    }

    if (valid) {
        var1 = asr64((int64_t)calib->dig_p9 * asr64(p, 13U) * asr64(p, 13U), 25U);
        var2 = asr64((int64_t)calib->dig_p8 * p, 19U);
        p = asr64(p + var1 + var2, 8U) + lsl64((int64_t)calib->dig_p7, 4U);

        /* The datasheet casts p to uint32_t unchecked. A negative p can only come from corrupted input, and converting
         * it would produce a plausible looking but wrong value. Return 0 instead: the same "no valid pressure" value
         * as the guards above, and physically impossible, so the caller can detect it. The upper end needs no
         * run-time check: p <= 1 644 691 440 is proven by the _Static_assert above. */
        if (p >= 0) {
            result = (uint32_t)p;
        }
    }

    return result;
}
