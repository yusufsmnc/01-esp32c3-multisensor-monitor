/**
 * @file lcd_page.h
 * @brief Text of the LCD pages (Step 7). Pure C: measured values in, two lines of 16 characters out.
 *
 * Separate from the display driver (lcd1602) so that every line can be tested without a display.
 */
#ifndef LCD_PAGE_H
#define LCD_PAGE_H

#include <stdint.h>

#include "esp_err.h"

#define LCD_PAGE_ROWS (2U)  /**< Lines per page. */
#define LCD_PAGE_COLS (16U) /**< Characters per line, without the terminating null character. */

/** State of a sensor as shown on the display. */
typedef enum {
    LCD_PAGE_NO_DATA = 0, /**< No measurement yet: "--". */
    LCD_PAGE_OK,          /**< The last measurement succeeded: "OK". */
    LCD_PAGE_ERR          /**< Init or the last measurement failed: "ERR". */
} lcd_page_state_t;

/** Content of page 1. The values of a sensor are ignored unless its state is LCD_PAGE_OK. */
typedef struct {
    lcd_page_state_t bmp_state;
    int32_t temp_centi_c; /**< Temperature in 0.01 degC. */
    uint32_t press_pa;    /**< Pressure in Pa, fraction cut off. */
    lcd_page_state_t mpu_state;
} lcd_page1_t;

/** Text of one page. Every line has exactly LCD_PAGE_COLS characters and is null-terminated. */
typedef struct {
    char line[LCD_PAGE_ROWS][LCD_PAGE_COLS + 1U];
} lcd_page_text_t;

/**
 * @brief Format page 1: temperature and pressure on line 1, the state of both sensors on line 2.
 *
 * Examples: " 24.7C  903.8hPa" / "BMP:OK    MPU:OK" and " --.-C ----.-hPa" / "BMP:ERR  MPU:ERR".
 * Values are rounded to the nearest digit, half away from zero. A value that does not fit is shown as '*' in the whole
 * field.
 *
 * @param[in]  page Values and states. Must not be NULL.
 * @param[out] text Both lines, completely overwritten. Must not be NULL.
 * @return ESP_OK, or ESP_ERR_INVALID_ARG for a NULL pointer (nothing is written).
 */
esp_err_t lcd_page1_format(const lcd_page1_t *page, lcd_page_text_t *text);

#endif /* LCD_PAGE_H */
