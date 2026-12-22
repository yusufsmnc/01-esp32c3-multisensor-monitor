/**
 * @file test_lcd_page.c
 * @brief Unity tests for lcd_page1_format(), run in QEMU (esp32c3).
 *
 * The expected lines are written by hand from SRS-APP-009, 012 and 014. The two exhaustive tests read the displayed
 * number back and check the definition of "nearest", so they need no expected values.
 */
#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#include "lcd_page.h"
#include "unity.h"

/* Measurement range of the BMP280 (datasheet BST-BMP280-DS001, table 2). */
#define TEMP_MIN_CENTI_C (-4000)
#define TEMP_MAX_CENTI_C (8500)
#define PRESS_MIN_PA     (30000U)
#define PRESS_MAX_PA     (110000U)

/* Unity calls these around every test; nothing to prepare. */
void setUp(void)
{
}
void tearDown(void)
{
}

/* Formats page 1 into a buffer full of garbage and checks what holds for every page: 16 characters per line. */
static lcd_page_text_t format(const lcd_page1_t *page)
{
    lcd_page_text_t text;

    (void)memset(&text, 0x5A, sizeof(text));
    TEST_ASSERT_EQUAL(ESP_OK, lcd_page1_format(page, &text));
    for (uint32_t row = 0U; row < LCD_PAGE_ROWS; row++) {
        const char *const end = memchr(text.line[row], '\0', sizeof(text.line[row]));

        TEST_ASSERT_EQUAL_PTR(&text.line[row][LCD_PAGE_COLS], end);
    }
    return text;
}

/* Line 1 for a working BMP280. */
static void assert_values(const char *expected, int32_t temp_centi_c, uint32_t press_pa)
{
    const lcd_page1_t page = {.bmp_state = LCD_PAGE_OK, .temp_centi_c = temp_centi_c, .press_pa = press_pa};
    const lcd_page_text_t text = format(&page);

    TEST_ASSERT_EQUAL_STRING(expected, text.line[0]);
}

/* Line 2 for a pair of states. */
static void assert_states(const char *expected, lcd_page_state_t bmp, lcd_page_state_t mpu)
{
    const lcd_page1_t page = {.bmp_state = bmp, .temp_centi_c = 2470, .press_pa = 90380U, .mpu_state = mpu};
    const lcd_page_text_t text = format(&page);

    TEST_ASSERT_EQUAL_STRING(expected, text.line[1]);
}

/* Reads a right-aligned number with one decimal back as an integer in tenths. */
static int32_t parse_tenths(const char *field, uint32_t width)
{
    int32_t value = 0;
    bool negative = false;

    TEST_ASSERT_EQUAL_CHAR('.', field[width - 2U]);
    for (uint32_t i = 0U; i < width; i++) {
        if (field[i] == '-') {
            negative = true;
        } else if ((field[i] != ' ') && (field[i] != '.')) {
            TEST_ASSERT_TRUE((field[i] >= '0') && (field[i] <= '9'));
            value = (value * 10) + (field[i] - '0');
        } else {
            /* Padding or decimal point. */
        }
    }
    return negative ? -value : value;
}

/* Verifies: SRS-APP-009 */
static void test_page1_both_sensors_ok(void)
{
    const lcd_page1_t page = {
        .bmp_state = LCD_PAGE_OK, .temp_centi_c = 2470, .press_pa = 90380U, .mpu_state = LCD_PAGE_OK};
    const lcd_page_text_t text = format(&page);

    TEST_ASSERT_EQUAL_STRING(" 24.7C  903.8hPa", text.line[0]);
    TEST_ASSERT_EQUAL_STRING("BMP:OK    MPU:OK", text.line[1]);
}

/* Verifies: SRS-APP-009, SRS-APP-012 */
static void test_every_pair_of_states(void)
{
    assert_states("BMP:--    MPU:--", LCD_PAGE_NO_DATA, LCD_PAGE_NO_DATA);
    assert_states("BMP:--    MPU:OK", LCD_PAGE_NO_DATA, LCD_PAGE_OK);
    assert_states("BMP:--   MPU:ERR", LCD_PAGE_NO_DATA, LCD_PAGE_ERR);
    assert_states("BMP:OK    MPU:--", LCD_PAGE_OK, LCD_PAGE_NO_DATA);
    assert_states("BMP:OK    MPU:OK", LCD_PAGE_OK, LCD_PAGE_OK);
    assert_states("BMP:OK   MPU:ERR", LCD_PAGE_OK, LCD_PAGE_ERR);
    assert_states("BMP:ERR   MPU:--", LCD_PAGE_ERR, LCD_PAGE_NO_DATA);
    assert_states("BMP:ERR   MPU:OK", LCD_PAGE_ERR, LCD_PAGE_OK);
    assert_states("BMP:ERR  MPU:ERR", LCD_PAGE_ERR, LCD_PAGE_ERR);
}

/* The values of an earlier measurement are still in the structure and must not appear.
 * Verifies: SRS-APP-012 */
static void test_dashes_instead_of_old_values(void)
{
    static const lcd_page_state_t STATES[] = {LCD_PAGE_NO_DATA, LCD_PAGE_ERR};

    for (uint32_t i = 0U; i < (sizeof(STATES) / sizeof(STATES[0])); i++) {
        const lcd_page1_t page = {
            .bmp_state = STATES[i], .temp_centi_c = 2470, .press_pa = 90380U, .mpu_state = LCD_PAGE_OK};
        const lcd_page_text_t text = format(&page);

        TEST_ASSERT_EQUAL_STRING(" --.-C ----.-hPa", text.line[0]);
    }
}

/* A failed MPU-6500 must not hide the values of the BMP280.
 * Verifies: SRS-APP-012 */
static void test_values_do_not_depend_on_mpu(void)
{
    const lcd_page1_t page = {
        .bmp_state = LCD_PAGE_OK, .temp_centi_c = 2470, .press_pa = 90380U, .mpu_state = LCD_PAGE_ERR};
    const lcd_page_text_t text = format(&page);

    TEST_ASSERT_EQUAL_STRING(" 24.7C  903.8hPa", text.line[0]);
}

/* A zero-initialised page is the page shown at boot. An invalid state must not look like a working sensor.
 * Verifies: SRS-APP-012 */
static void test_zero_page_and_invalid_state(void)
{
    const lcd_page1_t zero = {0};
    const lcd_page1_t invalid = {.bmp_state = (lcd_page_state_t)7, .mpu_state = (lcd_page_state_t)7};
    lcd_page_text_t text = format(&zero);

    TEST_ASSERT_EQUAL_STRING(" --.-C ----.-hPa", text.line[0]);
    TEST_ASSERT_EQUAL_STRING("BMP:--    MPU:--", text.line[1]);

    text = format(&invalid);
    TEST_ASSERT_EQUAL_STRING(" --.-C ----.-hPa", text.line[0]);
    TEST_ASSERT_EQUAL_STRING("BMP:ERR  MPU:ERR", text.line[1]);
}

/* Verifies: SRS-APP-014 */
static void test_range_ends(void)
{
    assert_values("-40.0C  300.0hPa", TEMP_MIN_CENTI_C, PRESS_MIN_PA);
    assert_values(" 85.0C 1100.0hPa", TEMP_MAX_CENTI_C, PRESS_MAX_PA);
}

/* Half away from zero, carry into the next digits, no negative zero.
 * Verifies: SRS-APP-014 */
static void test_rounding(void)
{
    assert_values("  0.0C    0.0hPa", 0, 0U);
    assert_values("  0.0C    0.0hPa", 4, 4U);
    assert_values("  0.1C    0.1hPa", 5, 5U);
    assert_values("  0.0C    0.1hPa", -4, 14U);
    assert_values(" -0.1C    0.2hPa", -5, 15U);
    assert_values(" 10.0C 1000.0hPa", 995, 99995U);
    assert_values("  9.9C  999.9hPa", 994, 99994U);
    assert_values("-10.0C  904.0hPa", -995, 90395U);
}

/* The largest values that fit, the first ones that do not, and the ends of the integer types.
 * Verifies: SRS-APP-014 */
static void test_value_that_does_not_fit(void)
{
    assert_values("999.9C 9999.9hPa", 99994, 999994U);
    assert_values("*****C ******hPa", 99995, 999995U);
    assert_values("-99.9C    0.0hPa", -9994, 0U);
    assert_values("*****C    0.0hPa", -9995, 0U);
    assert_values("*****C ******hPa", INT32_MAX, UINT32_MAX);
    assert_values("*****C ******hPa", INT32_MIN, UINT32_MAX);
    /* One field that does not fit leaves the other one alone. */
    assert_values(" 24.7C ******hPa", 2470, 1234567U);
}

/* |10 x displayed - value| <= 5 for every temperature of the sensor.
 * Verifies: SRS-APP-014 */
static void test_every_temperature_is_nearest(void)
{
    lcd_page1_t page = {.bmp_state = LCD_PAGE_OK, .press_pa = 90380U};

    for (int32_t temp = TEMP_MIN_CENTI_C; temp <= TEMP_MAX_CENTI_C; temp++) {
        page.temp_centi_c = temp;
        const lcd_page_text_t text = format(&page);

        TEST_ASSERT_INT32_WITHIN(5, temp, 10 * parse_tenths(&text.line[0][0], 5U));
        TEST_ASSERT_EQUAL_STRING("C  903.8hPa", &text.line[0][5]);
    }
}

/* The same for every whole Pa of the pressure range.
 * Verifies: SRS-APP-014 */
static void test_every_pressure_is_nearest(void)
{
    lcd_page1_t page = {.bmp_state = LCD_PAGE_OK, .temp_centi_c = 2470};

    for (uint32_t press = PRESS_MIN_PA; press <= PRESS_MAX_PA; press++) {
        page.press_pa = press;
        const lcd_page_text_t text = format(&page);

        TEST_ASSERT_INT32_WITHIN(5, (int32_t)press, 10 * parse_tenths(&text.line[0][7], 6U));
        TEST_ASSERT_EQUAL_STRING_LEN(" 24.7C ", text.line[0], 7);
        TEST_ASSERT_EQUAL_STRING("hPa", &text.line[0][13]);
    }
}

/* Coding standard F3: public functions check their pointers. */
static void test_null_is_rejected(void)
{
    const lcd_page1_t page = {0};
    lcd_page_text_t text = {.line = {"unchanged", "unchanged"}};

    TEST_ASSERT_EQUAL(ESP_ERR_INVALID_ARG, lcd_page1_format(NULL, &text));
    TEST_ASSERT_EQUAL(ESP_ERR_INVALID_ARG, lcd_page1_format(&page, NULL));
    TEST_ASSERT_EQUAL_STRING("unchanged", text.line[0]);
    TEST_ASSERT_EQUAL_STRING("unchanged", text.line[1]);
}

void app_main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_page1_both_sensors_ok);
    RUN_TEST(test_every_pair_of_states);
    RUN_TEST(test_dashes_instead_of_old_values);
    RUN_TEST(test_values_do_not_depend_on_mpu);
    RUN_TEST(test_zero_page_and_invalid_state);
    RUN_TEST(test_range_ends);
    RUN_TEST(test_rounding);
    RUN_TEST(test_value_that_does_not_fit);
    RUN_TEST(test_every_temperature_is_nearest);
    RUN_TEST(test_every_pressure_is_nearest);
    RUN_TEST(test_null_is_rejected);
    (void)UNITY_END();
}
