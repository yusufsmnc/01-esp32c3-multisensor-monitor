/**
 * @file fake_lcd.c
 * @brief Simulated HD44780 display, see fake_lcd.h.
 */
#include "fake_lcd.h"

#include <stddef.h>
#include <string.h>

#include "esp_attr.h"
#include "esp_rom_sys.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#define FAKE_MAX_TRANSFERS (1024U) /* More than any test needs; later pulses are decoded but not recorded. */
#define FAKE_DDRAM_SIZE    (128U)
#define FAKE_LINE_LEN      (40U) /* Characters per line in memory, 16 of them visible. */
#define FAKE_LINE2_ADDR    (0x40U)
#define FAKE_LEFTOVER      ('#')

/* Execution times at the slowest permitted oscillator, 190 kHz (SRS-LCD-005). */
#define FAKE_EXEC_US  (60)
#define FAKE_CLEAR_US (2200)

/* DB3..DB0 are not connected; the controller has pull-ups on them. Matters in 8-bit mode only. */
#define FAKE_OPEN_NIBBLE (0x0FU)

typedef struct {
    bool active;
    bool halted;
    fake_lcd_pins_t pins;
    fake_lcd_state_t state;
    uint32_t high_nibble;
    uint8_t ddram[FAKE_DDRAM_SIZE];
    bool cgram_selected;
    uint32_t addr;
    /* Times since fake_lcd_reset(). */
    int64_t now_us;
    int64_t boot_us;
    int64_t busy_until_us;
    int64_t line_change_us; /* Last change of RS or data. */
    int64_t rise_us;
    int64_t fall_us;
    /* Output register and pins. */
    bool driven;
    uint32_t latch_rs;
    uint32_t latch_e;
    uint32_t latch_data;
    uint32_t rs;
    uint32_t e;
    uint32_t data;
    uint32_t calls;
    uint32_t fail_at; /* 0 = no call fails */
    esp_err_t fail_err;
    uint32_t halt_at; /* 0 = never */
    uint32_t task_delays;
    uint32_t transfers;
    fake_lcd_transfer_t log[FAKE_MAX_TRANSFERS];
    const char *violation;
} fake_state_t;

static fake_state_t s_fake;

/* The linker resolves the names; no header declares them. */
esp_err_t __wrap_gpio_config(const gpio_config_t *cfg);
esp_err_t __wrap_gpio_set_level(gpio_num_t gpio_num, uint32_t level);
esp_err_t __real_gpio_config(const gpio_config_t *cfg);
esp_err_t __real_gpio_set_level(gpio_num_t gpio_num, uint32_t level);
void __wrap_esp_rom_delay_us(uint32_t us);
void __real_esp_rom_delay_us(uint32_t us);
int64_t __wrap_esp_timer_get_time(void);
int64_t __real_esp_timer_get_time(void);
void __wrap_vTaskDelay(const TickType_t ticks);
void __real_vTaskDelay(const TickType_t ticks);

static void violation(const char *text)
{
    if (s_fake.violation == NULL) {
        s_fake.violation = text;
    }
}

/* Address counter: 0x00..0x27 and 0x40..0x67 with two lines (HD figure 5). */
static void advance_address(void)
{
    if (s_fake.state.increment) {
        s_fake.addr++;
        if (s_fake.addr == FAKE_LINE_LEN) {
            s_fake.addr = FAKE_LINE2_ADDR;
        } else if (s_fake.addr == (FAKE_LINE2_ADDR + FAKE_LINE_LEN)) {
            s_fake.addr = 0U;
        }
    } else if (s_fake.addr == 0U) {
        s_fake.addr = FAKE_LINE2_ADDR + FAKE_LINE_LEN - 1U;
    } else if (s_fake.addr == FAKE_LINE2_ADDR) {
        s_fake.addr = FAKE_LINE_LEN - 1U;
    } else {
        s_fake.addr--;
    }
}

/* Execute one instruction (HD table 6): the highest bit that is set selects it. */
static void execute(uint32_t value)
{
    fake_lcd_state_t *st = &s_fake.state;
    int64_t time_us = FAKE_EXEC_US;

    if ((value & 0x80U) != 0U) { /* Set display address */
        s_fake.addr = value & 0x7FU;
        s_fake.cgram_selected = false;
    } else if ((value & 0x40U) != 0U) { /* Set character generator address */
        s_fake.cgram_selected = true;
    } else if ((value & 0x20U) != 0U) { /* Function set */
        st->four_bit = ((value & 0x10U) == 0U);
        st->two_lines = ((value & 0x08U) != 0U);
        st->font_5x10 = ((value & 0x04U) != 0U);
    } else if ((value & 0x10U) != 0U) { /* Cursor or display shift */
        if ((value & 0x08U) != 0U) {
            st->shift = (st->shift + (((value & 0x04U) != 0U) ? (FAKE_LINE_LEN - 1U) : 1U)) % FAKE_LINE_LEN;
        }
    } else if ((value & 0x08U) != 0U) { /* Display on/off */
        st->display_on = ((value & 0x04U) != 0U);
        st->cursor_on = ((value & 0x02U) != 0U);
        st->blink_on = ((value & 0x01U) != 0U);
    } else if ((value & 0x04U) != 0U) { /* Entry mode */
        st->increment = ((value & 0x02U) != 0U);
        st->shift_on_write = ((value & 0x01U) != 0U);
    } else if (value != 0U) { /* 0x02, 0x03: home; 0x01: clear */
        if (value == 0x01U) {
            memset(s_fake.ddram, ' ', sizeof(s_fake.ddram));
            st->increment = true;
        }
        s_fake.addr = 0U;
        s_fake.cgram_selected = false;
        st->shift = 0U;
        time_us = FAKE_CLEAR_US;
    } else {
        /* 0x00 is no instruction. */
    }

    s_fake.busy_until_us = s_fake.now_us + time_us;
}

static void write_data(uint32_t value)
{
    if (!s_fake.cgram_selected) {
        s_fake.ddram[s_fake.addr % FAKE_DDRAM_SIZE] = (uint8_t)value;
        advance_address();
        if (s_fake.state.shift_on_write) {
            s_fake.state.shift = (s_fake.state.shift + 1U) % FAKE_LINE_LEN;
        }
    }
    s_fake.busy_until_us = s_fake.now_us + FAKE_EXEC_US;
}

/* Falling edge of E: the controller takes the four lines. */
static void latch_nibble(uint32_t rs, uint32_t nibble)
{
    uint32_t value = (nibble << 4U) | FAKE_OPEN_NIBBLE;
    bool complete = true;

    if (s_fake.state.four_bit) {
        value = (s_fake.high_nibble << 4U) | nibble;
        complete = s_fake.state.half_byte;
        s_fake.state.half_byte = !complete;
        s_fake.high_nibble = nibble;
    }

    if (complete) {
        if (rs != 0U) {
            write_data(value);
        } else {
            execute(value);
        }
    }
}

/* Give the pins new levels and check the timing (HD bus timing; the smallest step of the simulated time is 1 us). */
static void set_pins(uint32_t rs, uint32_t e, uint32_t data)
{
    if ((rs != s_fake.rs) || (data != s_fake.data)) {
        if (s_fake.e != 0U) {
            violation("RS or data changed while E was high");
        }
        if (s_fake.now_us == s_fake.fall_us) {
            violation("no hold time after E fell");
        }
        s_fake.line_change_us = s_fake.now_us;
        s_fake.rs = rs;
        s_fake.data = data;
    }

    if (e != s_fake.e) {
        s_fake.e = e;
        if (e != 0U) {
            if (s_fake.now_us == s_fake.line_change_us) {
                violation("no setup time before E rose");
            }
            if (s_fake.now_us == s_fake.fall_us) {
                violation("E low for less than 1 us");
            }
            if (s_fake.now_us < s_fake.busy_until_us) {
                violation("transfer while the display was busy");
            }
            s_fake.rise_us = s_fake.now_us;
        } else {
            if (s_fake.now_us == s_fake.rise_us) {
                violation("E high for less than 1 us");
            }
            s_fake.fall_us = s_fake.now_us;
            if (s_fake.transfers < FAKE_MAX_TRANSFERS) {
                s_fake.log[s_fake.transfers] = (fake_lcd_transfer_t){.rs = rs,
                                                                     .nibble = data,
                                                                     .rise_us = s_fake.rise_us - s_fake.boot_us,
                                                                     .fall_us = s_fake.fall_us - s_fake.boot_us};
            }
            s_fake.transfers++;
            latch_nibble(rs, data);
        }
    }
}

/* Count the call. Returns false if it must have no effect; then *err is the result. */
static bool begin_call(esp_err_t *err)
{
    *err = ESP_OK;
    if (s_fake.halted) {
        return false;
    }
    if ((s_fake.halt_at != 0U) && (s_fake.calls >= s_fake.halt_at)) {
        s_fake.halted = true;
        return false;
    }
    s_fake.calls++;
    if (s_fake.calls == s_fake.fail_at) {
        *err = s_fake.fail_err;
        return false;
    }

    return true;
}

/* The output registers hold 1 after a reset: worst case for a driver that enables E without setting it first. */
static void release_pins(void)
{
    s_fake.driven = false;
    s_fake.latch_rs = 1U;
    s_fake.latch_e = 1U;
    s_fake.latch_data = 0x0FU;
}

void fake_lcd_reset(const fake_lcd_pins_t *pins)
{
    memset(&s_fake, 0, sizeof(s_fake));
    memset(s_fake.ddram, FAKE_LEFTOVER, sizeof(s_fake.ddram));
    s_fake.pins = *pins;
    s_fake.state =
        (fake_lcd_state_t){.font_5x10 = true, .cursor_on = true, .blink_on = true, .shift_on_write = true, .shift = 3U};
    s_fake.cgram_selected = true;
    s_fake.line_change_us = -1;
    s_fake.rise_us = -1;
    s_fake.fall_us = -1;
    release_pins();
    s_fake.active = true;
}

void fake_lcd_stop(void)
{
    s_fake.active = false;
}

void fake_lcd_set_four_bit(bool half_byte, uint32_t nibble)
{
    s_fake.state.four_bit = true;
    s_fake.state.half_byte = half_byte;
    s_fake.high_nibble = nibble;
}

void fake_lcd_set_time(int64_t us)
{
    s_fake.boot_us = s_fake.now_us - us;
}

void fake_lcd_fail_call(uint32_t nth, esp_err_t err)
{
    s_fake.fail_at = nth;
    s_fake.fail_err = err;
}

void fake_lcd_halt_after_call(uint32_t nth)
{
    s_fake.halt_at = nth;
}

void fake_lcd_mcu_reset(bool data_falls_first)
{
    if (s_fake.e != 0U) {
        latch_nibble(s_fake.rs, data_falls_first ? 0U : s_fake.data);
    }
    s_fake.rs = 0U;
    s_fake.e = 0U;
    s_fake.data = 0U;
    release_pins();
    s_fake.now_us++; /* The edges of the reset itself are not checked. */
    s_fake.boot_us = s_fake.now_us;
    s_fake.halted = false;
    s_fake.halt_at = 0U;
}

fake_lcd_state_t fake_lcd_get_state(void)
{
    return s_fake.state;
}

void fake_lcd_get_line(uint32_t row, char text[FAKE_LCD_COLS + 1U])
{
    const uint32_t start = (row == 0U) ? 0U : FAKE_LINE2_ADDR;

    for (uint32_t col = 0U; col < FAKE_LCD_COLS; col++) {
        text[col] = (char)s_fake.ddram[start + ((col + s_fake.state.shift) % FAKE_LINE_LEN)];
    }
    text[FAKE_LCD_COLS] = '\0';
}

uint32_t fake_lcd_transfer_count(void)
{
    return s_fake.transfers;
}

fake_lcd_transfer_t fake_lcd_get_transfer(uint32_t index)
{
    const fake_lcd_transfer_t none = {0};

    return ((index < s_fake.transfers) && (index < FAKE_MAX_TRANSFERS)) ? s_fake.log[index] : none;
}

uint32_t fake_lcd_call_count(void)
{
    return s_fake.calls;
}

uint32_t fake_lcd_task_delay_count(void)
{
    return s_fake.task_delays;
}

int64_t fake_lcd_time(void)
{
    return s_fake.now_us - s_fake.boot_us;
}

const char *fake_lcd_violation(void)
{
    return s_fake.violation;
}

esp_err_t __wrap_gpio_config(const gpio_config_t *cfg)
{
    esp_err_t err = ESP_OK;

    if (!s_fake.active) {
        return __real_gpio_config(cfg);
    }
    if (begin_call(&err)) {
        uint64_t mask = (1ULL << (uint32_t)s_fake.pins.rs) | (1ULL << (uint32_t)s_fake.pins.e);

        for (uint32_t bit = 0U; bit < FAKE_LCD_DATA_PINS; bit++) {
            mask |= 1ULL << (uint32_t)s_fake.pins.data[bit];
        }
        if ((cfg->pin_bit_mask != mask) || (cfg->mode != GPIO_MODE_OUTPUT) ||
            (cfg->pull_up_en != GPIO_PULLUP_DISABLE) || (cfg->pull_down_en != GPIO_PULLDOWN_DISABLE) ||
            (cfg->intr_type != GPIO_INTR_DISABLE)) {
            violation("gpio_config() with other pins or settings");
        }
        s_fake.driven = true;
        set_pins(s_fake.latch_rs, s_fake.latch_e, s_fake.latch_data);
    }

    return err;
}

esp_err_t IRAM_ATTR __wrap_gpio_set_level(gpio_num_t gpio_num, uint32_t level)
{
    esp_err_t err = ESP_OK;

    if (!s_fake.active) {
        return __real_gpio_set_level(gpio_num, level);
    }
    if (begin_call(&err)) {
        bool known = true;

        if (gpio_num == s_fake.pins.rs) {
            s_fake.latch_rs = level;
        } else if (gpio_num == s_fake.pins.e) {
            s_fake.latch_e = level;
        } else {
            known = false;
            for (uint32_t bit = 0U; bit < FAKE_LCD_DATA_PINS; bit++) {
                if (gpio_num == s_fake.pins.data[bit]) {
                    s_fake.latch_data = (s_fake.latch_data & ~(1UL << bit)) | (level << bit);
                    known = true;
                }
            }
        }
        if (!known) {
            violation("gpio_set_level() for another pin");
        }
        if (s_fake.driven) {
            set_pins(s_fake.latch_rs, s_fake.latch_e, s_fake.latch_data);
        }
    }

    return err;
}

/* The next three are also called by ESP-IDF, possibly while the flash cache is off: in RAM. */
void IRAM_ATTR __wrap_esp_rom_delay_us(uint32_t us)
{
    if (!s_fake.active) {
        __real_esp_rom_delay_us(us);
    } else if (!s_fake.halted) {
        s_fake.now_us += us;
    } else {
        /* Halted: the time stands still. */
    }
}

int64_t IRAM_ATTR __wrap_esp_timer_get_time(void)
{
    return s_fake.active ? (s_fake.now_us - s_fake.boot_us) : __real_esp_timer_get_time();
}

void IRAM_ATTR __wrap_vTaskDelay(const TickType_t ticks)
{
    if (!s_fake.active) {
        __real_vTaskDelay(ticks);
    } else if (!s_fake.halted) {
        s_fake.task_delays++;
        if (ticks > 0U) {
            s_fake.now_us += (int64_t)(ticks - 1U) * (1000000 / (int64_t)configTICK_RATE_HZ);
        }
    } else {
        /* Halted: the time stands still. */
    }
}
