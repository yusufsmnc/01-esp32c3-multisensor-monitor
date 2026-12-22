/**
 * @file lcd_page.c
 * @brief Text of the LCD pages, see lcd_page.h.
 *
 * Integer arithmetic only (the ESP32-C3 has no FPU) and no snprintf(): it would cut off or shift a value that is too
 * wide, here such a field must show '*'.
 *
 * Implements: SRS-NFR-001, SRS-NFR-002 (whole file)
 */
#include "lcd_page.h"

#include <stdbool.h>
#include <stddef.h>
#include <string.h>

/* Page 1, line 1: " 24.7C  903.8hPa". The units are part of the template and never change. */
#define P1_TEMP_COL    (0U)
#define P1_TEMP_WIDTH  (5U)
#define P1_PRESS_COL   (7U)
#define P1_PRESS_WIDTH (6U)
#define P1_DECIMALS    (1U)

/* Page 1, line 2: BMP block at the left edge, MPU block at the right edge. With fixed columns "MPU:ERR" would need a
 * 17th character. */
#define P1_BMP_STATE_COL (4U)
#define P1_LABEL_LEN     (4U) /* "MPU:" */

/* Divides by 10 and rounds to nearest, half away from zero. Rounds after the division, so INT32_MAX cannot overflow.
 * Implements: SRS-APP-014 */
static int32_t div10_nearest(int32_t value)
{
    int32_t quotient = value / 10;
    const int32_t rest = value % 10; /* Same sign as value. */

    if (rest >= 5) {
        quotient++;
    } else if (rest <= -5) {
        quotient--;
    } else {
        /* Already the nearest. */
    }

    return quotient;
}

/* Copies text without its null character to a column. The caller guarantees that it fits into the line. */
static void put_text(char *line, size_t col, const char *text)
{
    (void)memcpy(&line[col], text, strlen(text));
}

/* Writes value / 10^decimals right-aligned into a field of width characters; all '*' if it does not fit.
 * At least one digit stands before the decimal point. Zero has no sign.
 * Implements: SRS-APP-014 */
static void put_number(char *field, size_t width, int32_t value, uint32_t decimals)
{
    static const char DIGITS[] = "0123456789";
    const bool negative = (value < 0);
    /* Unsigned negation: also defined for INT32_MIN. */
    uint32_t rest = negative ? (0U - (uint32_t)value) : (uint32_t)value;
    uint32_t digits = 0U; /* Digits written so far. */
    size_t pos = width;   /* Everything from pos to the end of the field is written. */

    /* From the last digit to the first. */
    while ((pos > 0U) && ((rest > 0U) || (digits <= decimals))) {
        if ((decimals > 0U) && (digits == decimals)) {
            pos--;
            field[pos] = '.';
        }
        if (pos > 0U) {
            pos--;
            field[pos] = DIGITS[rest % 10U];
            rest /= 10U;
            digits++;
        }
    }

    const bool complete = (rest == 0U) && (digits > decimals);

    if (!complete || (negative && (pos == 0U))) {
        (void)memset(field, '*', width);
    } else {
        if (negative) {
            pos--;
            field[pos] = '-';
        }
        (void)memset(field, ' ', pos);
    }
}

static const char *state_to_str(lcd_page_state_t state)
{
    const char *str;

    switch (state) {
        case LCD_PAGE_NO_DATA:
            str = "--";
            break;
        case LCD_PAGE_OK:
            str = "OK";
            break;
        case LCD_PAGE_ERR:
        default:
            /* An invalid value must not look like a working sensor. */
            str = "ERR";
            break;
    }

    return str;
}

/* Fills both lines; the pointers are checked by the caller. */
static void format_page1(const lcd_page1_t *page, lcd_page_text_t *text)
{
    /* The templates show dashes and are overwritten only by valid values. */
    static const lcd_page_text_t TEMPLATE = {.line = {" --.-C ----.-hPa", "BMP:            "}};

    *text = TEMPLATE;

    if (page->bmp_state == LCD_PAGE_OK) {
        /* Whole Pa / 10 = 0.1 hPa. The result fits into int32_t: UINT32_MAX / 10 is about 429 million.
         * The cut-off fraction of a Pa cannot change the result: the rounding limit is a whole number (5 Pa). */
        uint32_t press_deci_hpa = page->press_pa / 10U;

        if ((page->press_pa % 10U) >= 5U) {
            press_deci_hpa++;
        }

        put_number(&text->line[0][P1_TEMP_COL], P1_TEMP_WIDTH, div10_nearest(page->temp_centi_c), P1_DECIMALS);
        put_number(&text->line[0][P1_PRESS_COL], P1_PRESS_WIDTH, (int32_t)press_deci_hpa, P1_DECIMALS);
    }

    const char *const mpu_state = state_to_str(page->mpu_state);
    const size_t mpu_state_col = LCD_PAGE_COLS - strlen(mpu_state);

    put_text(text->line[1], P1_BMP_STATE_COL, state_to_str(page->bmp_state));
    put_text(text->line[1], mpu_state_col - P1_LABEL_LEN, "MPU:");
    put_text(text->line[1], mpu_state_col, mpu_state);
}

/* Implements: SRS-APP-009, SRS-APP-012, SRS-APP-014 */
esp_err_t lcd_page1_format(const lcd_page1_t *page, lcd_page_text_t *text)
{
    esp_err_t err = ESP_ERR_INVALID_ARG;

    if ((page != NULL) && (text != NULL)) {
        format_page1(page, text);
        err = ESP_OK;
    }

    return err;
}
