/**
 * @file lcd1602.h
 * @brief 16x2 character LCD (HD44780 compatible) over a write-only 4-bit parallel interface (Step 7).
 *
 * Instructions, timing and bus sequence: Hitachi HD44780U datasheet (ADE-207-272), called "HD" below.
 *
 * RW is tied to GND, so nothing can be read back: ESP_OK means that the pins were driven, not that a display is
 * connected. The driver does not know the pins: the application passes them in lcd1602_config_t.
 * Not thread-safe: one task owns the display.
 */
#ifndef LCD1602_H
#define LCD1602_H

#include <stdbool.h>
#include <stdint.h>

#include "driver/gpio.h"
#include "esp_err.h"

#define LCD1602_ROWS (2U)  /**< Display lines. */
#define LCD1602_COLS (16U) /**< Characters per line. */

/** Number of data lines used in 4-bit mode (D4..D7). */
#define LCD1602_DATA_PINS (4U)

/**
 * Configuration passed by the application. All six pins must be different output-capable GPIOs.
 * Implements: SRS-LCD-007
 */
typedef struct {
    gpio_num_t pin_rs;                      /**< Register select: 0 = instruction, 1 = character data. */
    gpio_num_t pin_e;                       /**< Enable: the display latches a nibble on the falling edge. */
    gpio_num_t pin_data[LCD1602_DATA_PINS]; /**< [0] = D4 ... [3] = D7. */
} lcd1602_config_t;

/** Driver instance. Owned by the caller (static storage); fields are private to lcd1602.c. */
typedef struct {
    lcd1602_config_t cfg; /**< Copied from the caller. */
    bool ready;           /**< True after a successful init until the next init or a GPIO error. */
} lcd1602_t;

/**
 * @brief Configure the pins and initialise the display: 4-bit, 2 lines, 5x8 dots, cleared, cursor off.
 *
 * Works from any previous state of the display, so also after an ESP32 reset in the middle of a transfer.
 * Blocks the calling task until 40 ms after the start of esp_timer and for about 10 ms in addition. Task context only.
 *
 * @param[out] lcd Driver instance to initialise. Must not be NULL.
 * @param[in]  cfg Pins. Must not be NULL.
 * @return ESP_OK, ESP_ERR_INVALID_ARG for a NULL pointer or an invalid or repeated pin, or the GPIO driver error.
 */
esp_err_t lcd1602_init(lcd1602_t *lcd, const lcd1602_config_t *cfg);

/**
 * @brief Write text at a position. Characters outside the text keep their old content.
 *
 * Blocks for about 70 us per character plus 70 us for the position (busy wait, no task switch).
 * Character codes go to the display unchanged. ASCII 0x20..0x7D matches the usual A00 character ROM except for the
 * backslash, which is shown as a yen sign.
 *
 * After a GPIO driver error the display may have received half a byte: the instance is then no longer initialised, and
 * lcd1602_init() must be called again.
 *
 * @param[in,out] lcd Instance initialised by lcd1602_init().
 * @param[in] row  0 .. LCD1602_ROWS - 1.
 * @param[in] col  0 .. LCD1602_COLS - 1.
 * @param[in] text Null-terminated text that fits into the rest of the line. Must not be NULL.
 * @return ESP_OK, ESP_ERR_INVALID_ARG for NULL or a position or text outside the display (nothing is written),
 *         ESP_ERR_INVALID_STATE if the display is not initialised, or the GPIO driver error.
 */
esp_err_t lcd1602_write(lcd1602_t *lcd, uint8_t row, uint8_t col, const char *text);

#endif /* LCD1602_H */
