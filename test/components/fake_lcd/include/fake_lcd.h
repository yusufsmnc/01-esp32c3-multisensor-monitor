/**
 * @file fake_lcd.h
 * @brief Simulated HD44780 display on six GPIOs, for driver tests without hardware.
 *
 * Replaces the GPIO, delay and time functions the LCD driver calls (linker option --wrap, see CMakeLists.txt). The
 * model decodes the pin changes like the controller: 8-bit or 4-bit interface, a half received byte, display memory and
 * the execution time of every instruction. Datasheet: Hitachi HD44780U (ADE-207-272), called "HD" below.
 *
 * Time is simulated and only delays advance it, so the results do not depend on the speed of QEMU. GPIO calls take no
 * time and vTaskDelay(n) takes n - 1 ticks: both are the shortest possible case.
 *
 * Not simulated: signal levels, the real pulse width, the character shapes, reading (RW is tied to GND). The real
 * controller ignores a change of the line count or font after the first function set; the model accepts it. If the
 * ESP32 resets while E is HIGH, the model keeps the old RS level; that RS falls first is not covered.
 */
#ifndef FAKE_LCD_H
#define FAKE_LCD_H

#include <stdbool.h>
#include <stdint.h>

#include "driver/gpio.h"
#include "esp_err.h"

#define FAKE_LCD_DATA_PINS (4U)
#define FAKE_LCD_COLS      (16U)

/** Pins the display is connected to. */
typedef struct {
    gpio_num_t rs;
    gpio_num_t e;
    gpio_num_t data[FAKE_LCD_DATA_PINS]; /**< [0] = D4 ... [3] = D7. */
} fake_lcd_pins_t;

/** One E pulse. Times in us since the last ESP32 reset. */
typedef struct {
    uint32_t rs;
    uint32_t nibble;
    int64_t rise_us;
    int64_t fall_us;
} fake_lcd_transfer_t;

/** What the controller is set to. */
typedef struct {
    bool four_bit;  /**< Interface: 4-bit (true) or 8-bit. */
    bool half_byte; /**< 4-bit interface only: the high nibble was received, the low nibble is missing. */
    bool two_lines;
    bool font_5x10;
    bool display_on;
    bool cursor_on;
    bool blink_on;
    bool increment;
    bool shift_on_write;
    uint32_t shift; /**< Display shift, 0 = none. */
} fake_lcd_state_t;

/**
 * Start a test: new display in 8-bit mode, every other setting and the memory different from what the driver must set,
 * so that a missing instruction is noticed. Simulated time since the ESP32 reset is 0. Faults and counters are cleared.
 */
void fake_lcd_reset(const fake_lcd_pins_t *pins);

/** End of the test: the wrapped functions behave normally again. */
void fake_lcd_stop(void);

/** Put the display into 4-bit mode; with @p half_byte it has already received @p nibble as high nibble. */
void fake_lcd_set_four_bit(bool half_byte, uint32_t nibble);

/** Set the time since the ESP32 reset. */
void fake_lcd_set_time(int64_t us);

/** Make GPIO call number @p nth (1 = first after fake_lcd_reset()) return @p err without an effect. */
void fake_lcd_fail_call(uint32_t nth, esp_err_t err);

/** Halt the ESP32 after GPIO call number @p nth: later calls and delays have no effect, as if they never ran. */
void fake_lcd_halt_after_call(uint32_t nth);

/**
 * Reset the ESP32 while the display keeps its power. The pins become inputs and the pull-downs make them LOW. If E was
 * HIGH, that is a falling edge: the display receives the nibble that was on the lines, or 0 if @p data_falls_first.
 */
void fake_lcd_mcu_reset(bool data_falls_first);

fake_lcd_state_t fake_lcd_get_state(void);

/** Visible characters of a line (0 or 1), also if the display is off. @p text gets FAKE_LCD_COLS characters and a 0. */
void fake_lcd_get_line(uint32_t row, char text[FAKE_LCD_COLS + 1U]);

/** Number of E pulses since fake_lcd_reset(). */
uint32_t fake_lcd_transfer_count(void);

/** E pulse number @p index (0 = first); all 0 if there was no such pulse. */
fake_lcd_transfer_t fake_lcd_get_transfer(uint32_t index);

/** Number of gpio_config() and gpio_set_level() calls since fake_lcd_reset(), failed ones included. */
uint32_t fake_lcd_call_count(void);

/** Number of vTaskDelay() calls since fake_lcd_reset(). */
uint32_t fake_lcd_task_delay_count(void);

/** Time since the ESP32 reset. */
int64_t fake_lcd_time(void);

/**
 * Text of the first broken rule since fake_lcd_reset(), NULL if there was none:
 * - RS or data not stable before E rises, while E is HIGH, or when E falls; E not HIGH long enough;
 * - transfer while the display executes the instruction before;
 * - GPIO call for a pin that does not belong to the display, or gpio_config() with other settings than plain outputs.
 */
const char *fake_lcd_violation(void);

#endif /* FAKE_LCD_H */
