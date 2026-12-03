/**
 * @file bmp280_compensate.h
 * @brief BMP280 fixed-point compensation (Step 5, task 3c): raw ADC values -> temperature and pressure.
 *
 * Pure computation: depends only on <stdint.h>, no ESP-IDF or I2C headers, so the same file can be compiled
 * and unit-tested on a PC (host test). The driver (bmp280.h) includes this header and wraps the functions in
 * bmp280_compensate(), which adds the esp_err_t error handling.
 *
 * Formulas: Bosch BMP280 datasheet BST-BMP280-DS001 rev. 1.26, section 3.11.3 (rev. 1.1 of the code):
 * temperature with the 32-bit formula but 64-bit intermediates (no overflow for any 20-bit input, see the .c file),
 * pressure in 64-bit integer arithmetic.
 */
#ifndef BMP280_COMPENSATE_H
#define BMP280_COMPENSATE_H

#include <stdint.h>

/**
 * Factory trimming parameters (datasheet 3.11.2), read once at init from registers 0x88..0x9F.
 * Each value is 16 bits, stored LSB first. Field names map to the datasheet names (dig_t1 = dig_T1).
 */
typedef struct {
    uint16_t dig_t1; /**< 0x88/0x89, unsigned. */
    int16_t dig_t2;  /**< 0x8A/0x8B, signed. */
    int16_t dig_t3;  /**< 0x8C/0x8D, signed. */
    uint16_t dig_p1; /**< 0x8E/0x8F, unsigned; divisor in the pressure formula, never 0 on a good part. */
    int16_t dig_p2;  /**< 0x90/0x91, signed. */
    int16_t dig_p3;  /**< 0x92/0x93, signed. */
    int16_t dig_p4;  /**< 0x94/0x95, signed. */
    int16_t dig_p5;  /**< 0x96/0x97, signed. */
    int16_t dig_p6;  /**< 0x98/0x99, signed. */
    int16_t dig_p7;  /**< 0x9A/0x9B, signed. */
    int16_t dig_p8;  /**< 0x9C/0x9D, signed. */
    int16_t dig_p9;  /**< 0x9E/0x9F, signed. */
} bmp280_calib_t;

/**
 * Raw (uncompensated) ADC outputs of one measurement, right-aligned 20-bit values (datasheet 3.9, tables 24-25).
 * Unsigned on the wire; stored as int32_t because the compensation formula (datasheet 3.11.3) expects
 * "20 bit format, positive, stored in a 32 bit signed integer".
 */
typedef struct {
    int32_t adc_t; /**< ut[19:0] from 0xFA..0xFC. */
    int32_t adc_p; /**< up[19:0] from 0xF7..0xF9. */
} bmp280_raw_t;

/**
 * @brief Compensated temperature (datasheet 3.11.3, bmp280_compensate_T_int32).
 * @param[in]  calib  Calibration data; must not be NULL (checked by the caller, bmp280_compensate()).
 * @param[in]  adc_t  Raw 20-bit temperature, 0..0xFFFFF.
 * @param[out] t_fine Fine temperature for bmp280_comp_pressure(); must not be NULL.
 * @return Temperature in 0.01 degC (2512 = 25.12 degC).
 */
int32_t bmp280_comp_temperature(const bmp280_calib_t *calib, int32_t adc_t, int32_t *t_fine);

/**
 * @brief Compensated pressure (datasheet 3.11.3, bmp280_compensate_P_int64).
 * @param[in] calib  Calibration data; must not be NULL.
 * @param[in] adc_p  Raw 20-bit pressure, 0..0xFFFFF.
 * @param[in] t_fine From bmp280_comp_temperature() of the SAME measurement (same burst read).
 * @return Pressure in Pa, unsigned Q24.8 (24 integer + 8 fraction bits; datasheet example:
 *         24674867 / 256 = 96386.2 Pa),
 *         or 0 if there is no valid pressure: the formula's divisor is 0 (datasheet guard), an intermediate
 *         product would overflow int64_t, or the result is negative. All of these need corrupted calibration or
 *         raw data; the result never exceeds 1 644 691 440 (about 6.4e6 Pa), see bmp280_compensate.c.
 */
uint32_t bmp280_comp_pressure(const bmp280_calib_t *calib, int32_t adc_p, int32_t t_fine);

#endif /* BMP280_COMPENSATE_H */
