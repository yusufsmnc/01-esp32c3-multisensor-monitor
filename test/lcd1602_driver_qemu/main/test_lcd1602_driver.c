/**
 * @file test_lcd1602_driver.c
 * @brief Unity tests for lcd1602.c on a simulated display (fake_lcd), run in QEMU (esp32c3).
 *
 * Instruction codes and times are written out here from the HD44780U datasheet instead of being shared with the driver,
 * so a wrong constant in the driver makes a test fail.
 */
#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#include "esp_log.h"
#include "fake_lcd.h"
#include "lcd1602.h"
#include "unity.h"

/* A code the driver never creates itself, so seeing it proves the GPIO error was passed on unchanged. */
#define GPIO_ERROR (ESP_ERR_NOT_FINISHED)

#define PIN_COUNT (6U)
#define ROWS      (2U)
#define COLS      (16U)

/* E pulses of a successful init: 4 single nibbles, 5 bytes. */
#define INIT_TRANSFERS (14U)

/* Not the pins of the project's board, so pins fixed in the driver would not match. Lowest and highest GPIO included.
 */
static const lcd1602_config_t s_test_cfg = {
    .pin_rs = GPIO_NUM_21, .pin_e = GPIO_NUM_0, .pin_data = {GPIO_NUM_7, GPIO_NUM_2, GPIO_NUM_20, GPIO_NUM_6}};

static const char *const LINE_1 = "0123456789ABCDEF";
static const char *const LINE_2 = "fedcba9876543210";
static const char *const BLANK = "                ";

static lcd1602_t s_lcd;

static void connect(const lcd1602_config_t *cfg)
{
    const fake_lcd_pins_t pins = {.rs = cfg->pin_rs,
                                  .e = cfg->pin_e,
                                  .data = {cfg->pin_data[0], cfg->pin_data[1], cfg->pin_data[2], cfg->pin_data[3]}};

    fake_lcd_reset(&pins);
}

void setUp(void)
{
    connect(&s_test_cfg);
    memset(&s_lcd, 0xA5, sizeof(s_lcd)); /* Garbage like in an uninitialised instance. */
}

/* Bus timing and execution times hold for everything a test sent. */
/* Verifies: SRS-LCD-004, SRS-LCD-005 */
static void check_violations(void)
{
    if (fake_lcd_violation() != NULL) {
        TEST_FAIL_MESSAGE(fake_lcd_violation());
    }
}

void tearDown(void)
{
    fake_lcd_stop();
    check_violations();
}

/* Start again inside a test. The reset clears the violation, so it is checked first. */
static void restart(void)
{
    check_violations();
    setUp();
}

static void init_ok(void)
{
    TEST_ASSERT_EQUAL_HEX32(ESP_OK, lcd1602_init(&s_lcd, &s_test_cfg));
}

static void write_ok(uint8_t row, uint8_t col, const char *text)
{
    TEST_ASSERT_EQUAL_HEX32(ESP_OK, lcd1602_write(&s_lcd, row, col, text));
}

static void assert_line(uint32_t row, const char *expected)
{
    char text[FAKE_LCD_COLS + 1U];

    fake_lcd_get_line(row, text);
    TEST_ASSERT_EQUAL_STRING(expected, text);
}

/* Display settings after init. */
static void assert_configured(void)
{
    const fake_lcd_state_t st = fake_lcd_get_state();

    TEST_ASSERT_TRUE(st.four_bit);
    TEST_ASSERT_FALSE(st.half_byte);
    TEST_ASSERT_TRUE(st.two_lines);
    TEST_ASSERT_FALSE(st.font_5x10);
    TEST_ASSERT_TRUE(st.display_on);
    TEST_ASSERT_FALSE(st.cursor_on);
    TEST_ASSERT_FALSE(st.blink_on);
    TEST_ASSERT_TRUE(st.increment);
    TEST_ASSERT_FALSE(st.shift_on_write);
    TEST_ASSERT_EQUAL_UINT32(0U, st.shift);
}

/* Init from the present state, then use the whole display. */
static void assert_init_and_write_work(void)
{
    init_ok();
    assert_configured();
    assert_line(0U, BLANK);
    assert_line(1U, BLANK);
    write_ok(0U, 0U, LINE_1);
    write_ok(1U, 0U, LINE_2);
    assert_line(0U, LINE_1);
    assert_line(1U, LINE_2);
}

/* Verifies: SRS-LCD-001, SRS-LCD-004 */
static void test_init_sends_the_datasheet_sequence(void)
{
    static const uint8_t EXPECTED[INIT_TRANSFERS] = {0x3U, 0x3U, 0x3U, 0x2U, 0x2U, 0x8U, 0x0U,
                                                     0x8U, 0x0U, 0x1U, 0x0U, 0x6U, 0x0U, 0xCU};

    init_ok();
    TEST_ASSERT_EQUAL_UINT32(INIT_TRANSFERS, fake_lcd_transfer_count());
    for (uint32_t i = 0U; i < INIT_TRANSFERS; i++) {
        TEST_ASSERT_EQUAL_HEX32(EXPECTED[i], fake_lcd_get_transfer(i).nibble);
        TEST_ASSERT_EQUAL_UINT32(0U, fake_lcd_get_transfer(i).rs);
    }
    /* HD figure 24: more than 4.1 ms and more than 100 us. The model checks the other waits. */
    TEST_ASSERT_GREATER_THAN_INT64(4100, fake_lcd_get_transfer(1U).rise_us - fake_lcd_get_transfer(0U).fall_us);
    TEST_ASSERT_GREATER_THAN_INT64(100, fake_lcd_get_transfer(2U).rise_us - fake_lcd_get_transfer(1U).fall_us);
    assert_configured();
}

/* The caller can use the display at once: the wait after the last instruction belongs to init and write. */
/* Verifies: SRS-LCD-005 */
static void test_functions_return_after_the_execution_time(void)
{
    init_ok();
    TEST_ASSERT_GREATER_OR_EQUAL_INT64(60, fake_lcd_time() - fake_lcd_get_transfer(INIT_TRANSFERS - 1U).fall_us);
    write_ok(0U, 0U, "A");
    TEST_ASSERT_GREATER_OR_EQUAL_INT64(60,
                                       fake_lcd_time() - fake_lcd_get_transfer(fake_lcd_transfer_count() - 1U).fall_us);
}

/* Upper limits: the calls block the main loop (header: about 10 ms and 70 us per byte). */
static void test_functions_do_not_block_longer_than_documented(void)
{
    fake_lcd_set_time(40000); /* No power-up wait. */
    init_ok();
    TEST_ASSERT_LESS_THAN_INT64(40000 + 11000, fake_lcd_time());

    const int64_t start_us = fake_lcd_time();
    write_ok(0U, 0U, LINE_1);
    TEST_ASSERT_LESS_THAN_INT64(17 * 75, fake_lcd_time() - start_us); /* Address and 16 characters. */
}

/* Verifies: SRS-LCD-001, SRS-LCD-003 */
static void test_init_works_from_every_interface_state(void)
{
    assert_init_and_write_work(); /* 8-bit, as after power-up */

    restart();
    fake_lcd_set_four_bit(false, 0U);
    assert_init_and_write_work();

    for (uint32_t nibble = 0U; nibble <= 0x0FU; nibble++) {
        restart();
        fake_lcd_set_four_bit(true, nibble);
        assert_init_and_write_work();
    }
}

/* Halt the ESP32 after every single GPIO call of a write, reset it, and start again. */
/* Verifies: SRS-LCD-003 */
static void test_reset_at_every_point_of_a_write(void)
{
    init_ok();
    const uint32_t first = fake_lcd_call_count();
    write_ok(1U, 5U, "Az");
    const uint32_t last = fake_lcd_call_count();

    TEST_ASSERT_GREATER_THAN_UINT32(first, last);
    for (uint32_t call = first; call <= last; call++) {
        for (uint32_t variant = 0U; variant < 2U; variant++) {
            restart();
            init_ok();
            fake_lcd_halt_after_call(call);
            write_ok(1U, 5U, "Az");
            TEST_ASSERT_EQUAL_UINT32(call, fake_lcd_call_count());
            fake_lcd_mcu_reset(variant == 1U);
            assert_init_and_write_work();
        }
    }
}

/* Verifies: SRS-LCD-003 */
static void test_reset_at_every_point_of_init(void)
{
    init_ok();
    const uint32_t last = fake_lcd_call_count();

    for (uint32_t call = 1U; call <= last; call++) {
        for (uint32_t variant = 0U; variant < 2U; variant++) {
            restart();
            fake_lcd_halt_after_call(call);
            init_ok();
            TEST_ASSERT_EQUAL_UINT32(call, fake_lcd_call_count());
            fake_lcd_mcu_reset(variant == 1U);
            assert_init_and_write_work();
        }
    }
}

/* Verifies: SRS-LCD-002 */
static void test_init_waits_for_the_power_up_time(void)
{
    static const int64_t EARLY_US[] = {0, 1, 9999, 10000, 10001, 29999, 30000, 39999};
    static const int64_t LATE_US[] = {40000, 40001, 5000000, 5000000000};

    for (size_t i = 0U; i < (sizeof(EARLY_US) / sizeof(EARLY_US[0])); i++) {
        restart();
        fake_lcd_set_time(EARLY_US[i]);
        init_ok();
        TEST_ASSERT_GREATER_OR_EQUAL_INT64(40000, fake_lcd_get_transfer(0U).rise_us);
        TEST_ASSERT_LESS_THAN_INT64(60000, fake_lcd_get_transfer(0U).rise_us); /* At most two ticks too long. */
    }
    for (size_t i = 0U; i < (sizeof(LATE_US) / sizeof(LATE_US[0])); i++) {
        restart();
        fake_lcd_set_time(LATE_US[i]);
        init_ok();
        TEST_ASSERT_EQUAL_UINT32(0U, fake_lcd_task_delay_count());
    }
}

/* Verifies: SRS-LCD-007 */
static void test_pins_come_from_the_caller(void)
{
    /* Every pin of the test configuration has another function here. */
    lcd1602_config_t cfg = {
        .pin_rs = GPIO_NUM_6, .pin_e = GPIO_NUM_21, .pin_data = {GPIO_NUM_0, GPIO_NUM_7, GPIO_NUM_2, GPIO_NUM_20}};

    assert_init_and_write_work();

    check_violations();
    connect(&cfg);
    TEST_ASSERT_EQUAL_HEX32(ESP_OK, lcd1602_init(&s_lcd, &cfg));
    memset(&cfg, 0, sizeof(cfg)); /* The driver must have its own copy. */
    write_ok(0U, 0U, LINE_1);
    write_ok(1U, 0U, LINE_2);
    assert_line(0U, LINE_1);
    assert_line(1U, LINE_2);
}

static void set_pin(lcd1602_config_t *cfg, uint32_t index, gpio_num_t pin)
{
    if (index == 0U) {
        cfg->pin_rs = pin;
    } else if (index == 1U) {
        cfg->pin_e = pin;
    } else {
        cfg->pin_data[index - 2U] = pin;
    }
}

static void assert_pins_rejected(const lcd1602_config_t *cfg)
{
    TEST_ASSERT_EQUAL_HEX32(ESP_ERR_INVALID_ARG, lcd1602_init(&s_lcd, cfg));
    TEST_ASSERT_EQUAL_UINT32(0U, fake_lcd_call_count());
    TEST_ASSERT_EQUAL_HEX32(ESP_ERR_INVALID_STATE, lcd1602_write(&s_lcd, 0U, 0U, "A"));
}

/* Verifies: SRS-LCD-006 */
static void test_init_rejects_invalid_and_repeated_pins(void)
{
    static const gpio_num_t INVALID[] = {GPIO_NUM_NC, GPIO_NUM_MAX, (gpio_num_t)64, (gpio_num_t)-64};

    for (uint32_t pin = 0U; pin < PIN_COUNT; pin++) {
        for (size_t i = 0U; i < (sizeof(INVALID) / sizeof(INVALID[0])); i++) {
            lcd1602_config_t cfg = s_test_cfg;

            set_pin(&cfg, pin, INVALID[i]);
            assert_pins_rejected(&cfg);
        }
        for (uint32_t other = pin + 1U; other < PIN_COUNT; other++) {
            lcd1602_config_t cfg = s_test_cfg;

            set_pin(&cfg, pin, GPIO_NUM_10);
            set_pin(&cfg, other, GPIO_NUM_10);
            assert_pins_rejected(&cfg);
        }
    }
}

/* Verifies: SRS-LCD-006 */
static void test_write_reaches_every_position(void)
{
    init_ok();
    for (uint32_t row = 0U; row < ROWS; row++) {
        for (uint32_t col = 0U; col < COLS; col++) {
            char expected[COLS + 1U];

            write_ok(0U, 0U, BLANK);
            write_ok(1U, 0U, BLANK);
            write_ok((uint8_t)row, (uint8_t)col, "X");
            memcpy(expected, BLANK, sizeof(expected));
            expected[col] = 'X';
            assert_line(row, expected);
            assert_line(1U - row, BLANK);
        }
    }
}

/* Verifies: SRS-LCD-006 */
static void test_write_keeps_the_other_characters(void)
{
    init_ok();
    write_ok(0U, 0U, LINE_1);
    write_ok(1U, 0U, LINE_2);
    write_ok(0U, 13U, "xyz"); /* Ends in the last column. */
    write_ok(1U, 3U, "--");
    assert_line(0U, "0123456789ABCxyz");
    assert_line(1U, "fed--a9876543210");

    write_ok(0U, 4U, ""); /* Empty text is valid and changes nothing. */
    assert_line(0U, "0123456789ABCxyz");
    assert_line(1U, "fed--a9876543210");
}

/* Verifies: SRS-LCD-004 */
static void test_write_sends_every_code_unchanged(void)
{
    init_ok();
    for (uint32_t code = 1U; code <= 0xFFU; code++) {
        const char text[2] = {(char)code, '\0'};
        const uint32_t before = fake_lcd_transfer_count();

        write_ok(0U, 0U, text);
        /* Address and character: RS is 0 for the first byte and 1 for both nibbles of the second. */
        TEST_ASSERT_EQUAL_UINT32(before + 4U, fake_lcd_transfer_count());
        if (before < 1000U) { /* The model records the first 1024 pulses only. */
            TEST_ASSERT_EQUAL_UINT32(0U, fake_lcd_get_transfer(before).rs);
            TEST_ASSERT_EQUAL_UINT32(0U, fake_lcd_get_transfer(before + 1U).rs);
            TEST_ASSERT_EQUAL_UINT32(1U, fake_lcd_get_transfer(before + 2U).rs);
            TEST_ASSERT_EQUAL_UINT32(1U, fake_lcd_get_transfer(before + 3U).rs);
        }
        char line[FAKE_LCD_COLS + 1U];
        fake_lcd_get_line(0U, line);
        TEST_ASSERT_EQUAL_HEX8(code, (uint8_t)line[0]);
    }
}

/* Verifies: SRS-LCD-006 */
static void test_write_rejects_everything_outside_the_display(void)
{
    init_ok();
    write_ok(0U, 0U, LINE_1);
    write_ok(1U, 0U, LINE_2);
    const uint32_t calls = fake_lcd_call_count();

    TEST_ASSERT_EQUAL_HEX32(ESP_ERR_INVALID_ARG, lcd1602_write(NULL, 0U, 0U, "A"));
    TEST_ASSERT_EQUAL_HEX32(ESP_ERR_INVALID_ARG, lcd1602_write(&s_lcd, 0U, 0U, NULL));
    TEST_ASSERT_EQUAL_HEX32(ESP_ERR_INVALID_ARG, lcd1602_write(&s_lcd, 2U, 0U, "A"));
    TEST_ASSERT_EQUAL_HEX32(ESP_ERR_INVALID_ARG, lcd1602_write(&s_lcd, UINT8_MAX, 0U, "A"));
    TEST_ASSERT_EQUAL_HEX32(ESP_ERR_INVALID_ARG, lcd1602_write(&s_lcd, 0U, 16U, ""));
    TEST_ASSERT_EQUAL_HEX32(ESP_ERR_INVALID_ARG, lcd1602_write(&s_lcd, 0U, UINT8_MAX, "A"));
    TEST_ASSERT_EQUAL_HEX32(ESP_ERR_INVALID_ARG, lcd1602_write(&s_lcd, 0U, 0U, "0123456789ABCDEFG"));
    TEST_ASSERT_EQUAL_HEX32(ESP_ERR_INVALID_ARG, lcd1602_write(&s_lcd, 1U, 15U, "AB"));

    TEST_ASSERT_EQUAL_UINT32(calls, fake_lcd_call_count());
    assert_line(0U, LINE_1);
    assert_line(1U, LINE_2);
}

/* Verifies: SRS-LCD-006 */
static void test_calls_without_successful_init_are_rejected(void)
{
    TEST_ASSERT_EQUAL_HEX32(ESP_ERR_INVALID_ARG, lcd1602_init(NULL, &s_test_cfg));
    TEST_ASSERT_EQUAL_HEX32(ESP_ERR_INVALID_ARG, lcd1602_init(&s_lcd, NULL));

    /* The instance still has the garbage from setUp(): the failed init must have marked it as not initialised. */
    TEST_ASSERT_EQUAL_HEX32(ESP_ERR_INVALID_STATE, lcd1602_write(&s_lcd, 0U, 0U, "A"));

    memset(&s_lcd, 0, sizeof(s_lcd));
    TEST_ASSERT_EQUAL_HEX32(ESP_ERR_INVALID_STATE, lcd1602_write(&s_lcd, 0U, 0U, "A"));
    TEST_ASSERT_EQUAL_UINT32(0U, fake_lcd_call_count());

    /* The same for an instance that worked before. */
    init_ok();
    const uint32_t calls = fake_lcd_call_count();
    TEST_ASSERT_EQUAL_HEX32(ESP_ERR_INVALID_ARG, lcd1602_init(&s_lcd, NULL));
    TEST_ASSERT_EQUAL_HEX32(ESP_ERR_INVALID_STATE, lcd1602_write(&s_lcd, 0U, 0U, "A"));
    TEST_ASSERT_EQUAL_UINT32(calls, fake_lcd_call_count());
}

/* Every GPIO call of init fails once, on an instance that worked before. */
/* Verifies: SRS-LCD-006 */
static void test_init_passes_on_error_of_every_gpio_call(void)
{
    init_ok();
    const uint32_t calls = fake_lcd_call_count();

    for (uint32_t nth = 1U; nth <= calls; nth++) {
        restart();
        init_ok();
        fake_lcd_fail_call(calls + nth, GPIO_ERROR);
        TEST_ASSERT_EQUAL_HEX32(GPIO_ERROR, lcd1602_init(&s_lcd, &s_test_cfg));
        TEST_ASSERT_EQUAL_UINT32(calls + nth, fake_lcd_call_count()); /* Nothing after the error. */
        TEST_ASSERT_EQUAL_HEX32(ESP_ERR_INVALID_STATE, lcd1602_write(&s_lcd, 0U, 0U, "A"));
        TEST_ASSERT_EQUAL_UINT32(calls + nth, fake_lcd_call_count());
        assert_init_and_write_work();
    }
}

/* Verifies: SRS-LCD-006 */
static void test_write_passes_on_error_of_every_gpio_call(void)
{
    init_ok();
    const uint32_t before = fake_lcd_call_count();
    write_ok(0U, 0U, "Az");
    const uint32_t calls = fake_lcd_call_count() - before;

    for (uint32_t nth = 1U; nth <= calls; nth++) {
        restart();
        init_ok();
        fake_lcd_fail_call(before + nth, GPIO_ERROR);
        TEST_ASSERT_EQUAL_HEX32(GPIO_ERROR, lcd1602_write(&s_lcd, 0U, 0U, "Az"));
        TEST_ASSERT_EQUAL_UINT32(before + nth, fake_lcd_call_count());
        /* The display may have half a byte: no write until the next init, which works from there. */
        TEST_ASSERT_EQUAL_HEX32(ESP_ERR_INVALID_STATE, lcd1602_write(&s_lcd, 0U, 0U, "A"));
        TEST_ASSERT_EQUAL_UINT32(before + nth, fake_lcd_call_count());
        assert_init_and_write_work();
    }
}

void app_main(void)
{
    esp_log_level_set("lcd1602", ESP_LOG_NONE); /* Hundreds of init calls. */

    UNITY_BEGIN();
    RUN_TEST(test_init_sends_the_datasheet_sequence);
    RUN_TEST(test_functions_return_after_the_execution_time);
    RUN_TEST(test_functions_do_not_block_longer_than_documented);
    RUN_TEST(test_init_works_from_every_interface_state);
    RUN_TEST(test_reset_at_every_point_of_a_write);
    RUN_TEST(test_reset_at_every_point_of_init);
    RUN_TEST(test_init_waits_for_the_power_up_time);
    RUN_TEST(test_pins_come_from_the_caller);
    RUN_TEST(test_init_rejects_invalid_and_repeated_pins);
    RUN_TEST(test_write_reaches_every_position);
    RUN_TEST(test_write_keeps_the_other_characters);
    RUN_TEST(test_write_sends_every_code_unchanged);
    RUN_TEST(test_write_rejects_everything_outside_the_display);
    RUN_TEST(test_calls_without_successful_init_are_rejected);
    RUN_TEST(test_init_passes_on_error_of_every_gpio_call);
    RUN_TEST(test_write_passes_on_error_of_every_gpio_call);
    (void)UNITY_END();
}
