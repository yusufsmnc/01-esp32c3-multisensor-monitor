/**
 * @file lcd1602.c
 * @brief HD44780 compatible 16x2 LCD driver, write-only 4-bit interface (Step 7).
 *
 * Datasheet: Hitachi HD44780U (ADE-207-272), called "HD" below.
 *
 * Implements: SRS-NFR-001, SRS-NFR-002 (whole file)
 */
#include "lcd1602.h"

#include <stddef.h>

#include "esp_log.h"
#include "esp_rom_sys.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

/** Earliest esp_timer time of the first instruction: more than 40 ms after VCC reaches 2.7 V (HD figure 24). */
#define LCD_POWER_UP_US (40000)

/** Function set 0x3 (8-bit interface) as a single nibble, sent three times (HD figure 24). */
#define LCD_NIBBLE_8BIT (0x3U)
/** Function set 0x2 (4-bit interface) as a single nibble; full bytes follow only after this one. */
#define LCD_NIBBLE_4BIT (0x2U)

/* Instruction codes (HD table 6). */
#define LCD_CMD_CLEAR        (0x01U) /**< Clear the display, address 0. */
#define LCD_CMD_ENTRY_MODE   (0x06U) /**< I/D = 1: address increments; S = 0: no display shift. */
#define LCD_CMD_DISPLAY_OFF  (0x08U) /**< D = C = B = 0. */
#define LCD_CMD_DISPLAY_ON   (0x0CU) /**< D = 1, cursor and blinking off. */
#define LCD_CMD_FUNCTION_SET (0x28U) /**< DL = 0: 4-bit; N = 1: 2 lines; F = 0: 5x8 dots. */
#define LCD_CMD_SET_DDRAM    (0x80U) /**< Set the display address; bits 6..0 = address. */

/** Display address of the first character of line 2 (HD figure 5); line 1 starts at 0x00. */
#define LCD_LINE2_ADDR (0x40U)

/* Waits. The busy flag cannot be read (RW at GND), so every wait covers the slowest permitted oscillator: the
 * datasheet times hold at 270 kHz and are scaled to 190 kHz (SRS-LCD-005). */
#define LCD_WAIT_INIT1_US (4500U) /**< After the first 0x3: more than 4.1 ms (HD figure 24). */
#define LCD_WAIT_INIT2_US (150U)  /**< After the second 0x3: more than 100 us (HD figure 24). */
#define LCD_WAIT_EXEC_US  (60U)   /**< (37 + 4) us x 270 / 190 = 58.3 us. */
#define LCD_WAIT_CLEAR_US (2200U) /**< 1.52 ms x 270 / 190 = 2.16 ms. */

/** One phase of the E pulse: setup, high, low. HD needs 60 ns, 450 ns and a cycle of 1000 ns; 1 us is the smallest
 * step of esp_rom_delay_us(). */
#define LCD_E_PHASE_US (1U)

/** One transfer of the init sequence and the wait after it. */
typedef struct {
    uint32_t value;
    uint32_t wait_us;
} lcd_step_t;

/**
 * @brief Put 4 bits on D4..D7 and pulse E. RS must already be set.
 *
 * An interrupt or task switch in between only makes the pulse longer, which the display allows, so no critical
 * section is needed.
 *
 * Implements: SRS-LCD-004
 */
static esp_err_t send_nibble(const lcd1602_t *lcd, uint32_t nibble)
{
    esp_err_t err = ESP_OK;

    for (uint32_t bit = 0U; (bit < LCD1602_DATA_PINS) && (err == ESP_OK); bit++) {
        err = gpio_set_level(lcd->cfg.pin_data[bit], (nibble >> bit) & 1U);
    }

    if (err == ESP_OK) {
        esp_rom_delay_us(LCD_E_PHASE_US);
        err = gpio_set_level(lcd->cfg.pin_e, 1U);
    }

    if (err == ESP_OK) {
        esp_rom_delay_us(LCD_E_PHASE_US);
        err = gpio_set_level(lcd->cfg.pin_e, 0U); /* The display latches the nibble here. */
        esp_rom_delay_us(LCD_E_PHASE_US);
    }

    return err;
}

/**
 * @brief Send one byte, high nibble first, and wait until the display has executed it.
 * @param rs_level 0 = instruction, 1 = character data.
 *
 * Implements: SRS-LCD-004, SRS-LCD-005
 */
static esp_err_t send_byte(const lcd1602_t *lcd, uint32_t rs_level, uint32_t value, uint32_t wait_us)
{
    esp_err_t err = gpio_set_level(lcd->cfg.pin_rs, rs_level);

    if (err == ESP_OK) {
        err = send_nibble(lcd, (value >> 4U) & 0x0FU);
    }

    if (err == ESP_OK) {
        err = send_nibble(lcd, value & 0x0FU);
    }

    if (err == ESP_OK) {
        esp_rom_delay_us(wait_us);
    }

    return err;
}

/**
 * @brief Add one pin to the GPIO mask.
 * @return ESP_ERR_INVALID_ARG if the pin does not exist (the shift would be undefined) or is already in the mask.
 */
static esp_err_t add_pin(uint64_t *mask, gpio_num_t pin)
{
    esp_err_t err = ESP_ERR_INVALID_ARG;
    const int32_t number = (int32_t)pin;

    if ((number >= 0) && (number < (int32_t)GPIO_NUM_MAX)) {
        const uint64_t pin_bit = 1ULL << (uint32_t)number;

        if ((*mask & pin_bit) == 0U) {
            *mask |= pin_bit;
            err = ESP_OK;
        }
    }

    return err;
}

/**
 * @brief Check the six pins and make them outputs with E and RS LOW. D4..D7 keep the level of their output register,
 * which has no effect while E is LOW.
 */
static esp_err_t configure_pins(const lcd1602_config_t *cfg)
{
    uint64_t mask = 0U;
    esp_err_t err = add_pin(&mask, cfg->pin_rs);

    if (err == ESP_OK) {
        err = add_pin(&mask, cfg->pin_e);
    }

    for (uint32_t bit = 0U; (bit < LCD1602_DATA_PINS) && (err == ESP_OK); bit++) {
        err = add_pin(&mask, cfg->pin_data[bit]);
    }

    /* E must be LOW before the output driver is enabled: a pulse on it would be a transfer. */
    if (err == ESP_OK) {
        err = gpio_set_level(cfg->pin_e, 0U);
        /* On a second init the display may still execute the transfer before, or one that this edge completed. */
        esp_rom_delay_us(LCD_WAIT_CLEAR_US);
    }

    if (err == ESP_OK) {
        const gpio_config_t io_cfg = {
            .pin_bit_mask = mask,
            .mode = GPIO_MODE_OUTPUT,
            .pull_up_en = GPIO_PULLUP_DISABLE,
            .pull_down_en = GPIO_PULLDOWN_DISABLE,
            .intr_type = GPIO_INTR_DISABLE,
        };
        err = gpio_config(&io_cfg);
    }

    /* RS selects the instruction register for the whole init sequence. */
    if (err == ESP_OK) {
        err = gpio_set_level(cfg->pin_rs, 0U);
    }

    return err;
}

/**
 * @brief Block until LCD_POWER_UP_US after the start of esp_timer; returns at once if that time has passed.
 *
 * Implements: SRS-LCD-002
 */
static void wait_power_up(void)
{
    const int64_t remaining_us = (int64_t)LCD_POWER_UP_US - esp_timer_get_time();

    if (remaining_us > 0) {
        const int64_t tick_us = 1000000 / (int64_t)configTICK_RATE_HZ;
        /* Round up, plus one tick: vTaskDelay(n) can return up to one tick early. */
        const int64_t ticks = ((remaining_us + (tick_us - 1)) / tick_us) + 1;
        vTaskDelay((TickType_t)ticks);
    }
}

/**
 * @brief Send the instruction sequence for the 4-bit interface (HD figure 24).
 *
 * The display may be in 8-bit mode (after power-up), in 4-bit mode, or in 4-bit mode with half a byte received (ESP32
 * reset during a transfer). Three times 0x3 ends in 8-bit mode from each of these states; only then can 0x2 select
 * 4-bit mode with a known nibble order.
 *
 * Implements: SRS-LCD-001, SRS-LCD-003
 */
static esp_err_t send_init_sequence(const lcd1602_t *lcd)
{
    static const lcd_step_t NIBBLES[] = {
        {LCD_NIBBLE_8BIT, LCD_WAIT_INIT1_US},
        {LCD_NIBBLE_8BIT, LCD_WAIT_INIT2_US},
        {LCD_NIBBLE_8BIT, LCD_WAIT_EXEC_US},
        {LCD_NIBBLE_4BIT, LCD_WAIT_EXEC_US},
    };
    static const lcd_step_t COMMANDS[] = {
        {LCD_CMD_FUNCTION_SET, LCD_WAIT_EXEC_US}, {LCD_CMD_DISPLAY_OFF, LCD_WAIT_EXEC_US},
        {LCD_CMD_CLEAR, LCD_WAIT_CLEAR_US},       {LCD_CMD_ENTRY_MODE, LCD_WAIT_EXEC_US},
        {LCD_CMD_DISPLAY_ON, LCD_WAIT_EXEC_US},
    };
    esp_err_t err = ESP_OK;

    for (size_t step = 0U; (step < (sizeof(NIBBLES) / sizeof(NIBBLES[0]))) && (err == ESP_OK); step++) {
        err = send_nibble(lcd, NIBBLES[step].value);
        esp_rom_delay_us(NIBBLES[step].wait_us);
    }

    for (size_t step = 0U; (step < (sizeof(COMMANDS) / sizeof(COMMANDS[0]))) && (err == ESP_OK); step++) {
        err = send_byte(lcd, 0U, COMMANDS[step].value, COMMANDS[step].wait_us);
    }

    return err;
}

esp_err_t lcd1602_init(lcd1602_t *lcd, const lcd1602_config_t *cfg)
{
    /* Block scope: only this function logs (MISRA Rule 8.9). */
    static const char *const TAG = "lcd1602";
    esp_err_t err = ESP_ERR_INVALID_ARG;

    if (lcd != NULL) {
        lcd->ready = false; /* Also if cfg is NULL: no write after a failed init. */
    }

    if ((lcd != NULL) && (cfg != NULL)) {
        lcd->cfg = *cfg;
        err = configure_pins(&lcd->cfg);

        if (err == ESP_OK) {
            wait_power_up();
            err = send_init_sequence(lcd);
        }

        lcd->ready = (err == ESP_OK);
    }

    if (err == ESP_OK) {
        /* "sent", not "ok": the display cannot answer. */
        // cppcheck-suppress [misra-c2012-10.1, misra-c2012-10.4] ; Deviation DEV-002: ESP-IDF log macro
        ESP_LOGI(TAG, "init: sent rs=%d e=%d d4=%d d5=%d d6=%d d7=%d", (int)cfg->pin_rs, (int)cfg->pin_e,
                 (int)cfg->pin_data[0], (int)cfg->pin_data[1], (int)cfg->pin_data[2], (int)cfg->pin_data[3]);
    } else {
        // cppcheck-suppress [misra-c2012-10.1, misra-c2012-10.4] ; Deviation DEV-002: ESP-IDF log macro
        ESP_LOGE(TAG, "init: failed (err=%s/0x%x)", esp_err_to_name(err), (unsigned)err);
    }

    return err;
}

/* Implements: SRS-LCD-006 */
esp_err_t lcd1602_write(lcd1602_t *lcd, uint8_t row, uint8_t col, const char *text)
{
    esp_err_t err = ESP_OK;
    uint32_t len = 0U;

    if ((lcd == NULL) || (text == NULL) || (row >= LCD1602_ROWS) || (col >= LCD1602_COLS)) {
        err = ESP_ERR_INVALID_ARG;
    } else if (!lcd->ready) {
        err = ESP_ERR_INVALID_STATE;
    } else {
        /* Bounded length: stops one character after the last one that fits. */
        const uint32_t space = LCD1602_COLS - (uint32_t)col;

        while ((len <= space) && (text[len] != '\0')) {
            len++;
        }
        if (len > space) {
            err = ESP_ERR_INVALID_ARG;
        }
    }

    if (err == ESP_OK) {
        uint32_t line_addr = 0U;

        if (row != 0U) {
            line_addr = LCD_LINE2_ADDR;
        }
        err = send_byte(lcd, 0U, LCD_CMD_SET_DDRAM | (line_addr + (uint32_t)col), LCD_WAIT_EXEC_US);

        for (uint32_t pos = 0U; (pos < len) && (err == ESP_OK); pos++) {
            err = send_byte(lcd, 1U, (uint32_t)(uint8_t)text[pos], LCD_WAIT_EXEC_US);
        }

        /* After an error the display may have half a byte; only the init sequence brings it back in step. */
        lcd->ready = (err == ESP_OK);
    }

    return err;
}
