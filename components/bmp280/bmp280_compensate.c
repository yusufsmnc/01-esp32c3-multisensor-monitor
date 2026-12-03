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
 */
#include "bmp280_compensate.h"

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

uint32_t bmp280_comp_pressure(const bmp280_calib_t *calib, int32_t adc_p, int32_t t_fine)
{
    uint32_t result = 0U;

    int64_t var1 = (int64_t)t_fine - 128000;
    int64_t var2 = var1 * var1 * (int64_t)calib->dig_p6;
    var2 = var2 + lsl64(var1 * (int64_t)calib->dig_p5, 17U);
    var2 = var2 + lsl64((int64_t)calib->dig_p4, 35U);
    var1 = asr64(var1 * var1 * (int64_t)calib->dig_p3, 8U) + lsl64(var1 * (int64_t)calib->dig_p2, 12U);
    var1 = asr64((lsl64(1, 47U) + var1) * (int64_t)calib->dig_p1, 33U);

    if (var1 != 0) { /* Divisor 0 only with bad calibration data: result stays 0, as in the datasheet. */
        int64_t p = 1048576 - (int64_t)adc_p; /* 1048576 = 2^20 */
        p = ((lsl64(p, 31U) - var2) * 3125) / var1;
        var1 = asr64((int64_t)calib->dig_p9 * asr64(p, 13U) * asr64(p, 13U), 25U);
        var2 = asr64((int64_t)calib->dig_p8 * p, 19U);
        p = asr64(p + var1 + var2, 8U) + lsl64((int64_t)calib->dig_p7, 4U);

        /* The datasheet casts p to uint32_t unchecked. Valid data gives about 7.7e6..2.8e7 (300..1100 hPa in Q24.8);
         * a negative or oversized p can only come from corrupted input, and converting it would produce a plausible
         * looking but wrong value. Return 0 instead: the same "no valid pressure" value as the divisor guard,
         * and physically impossible, so the caller can detect it. */
        if ((p >= 0) && (p <= (int64_t)UINT32_MAX)) {
            result = (uint32_t)p;
        }
    }

    return result;
}
