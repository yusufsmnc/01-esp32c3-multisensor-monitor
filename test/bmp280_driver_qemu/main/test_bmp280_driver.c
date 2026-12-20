/**
 * @file test_bmp280_driver.c
 * @brief Unity tests for bmp280.c on a simulated I2C bus (fake_i2c), run in QEMU (esp32c3).
 *
 * Register addresses and values are written out here from the datasheet (BST-BMP280-DS001 rev. 1.26, table 18)
 * instead of being shared with the driver, so a wrong constant in the driver makes a test fail.
 */
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "bmp280.h"
#include "esp_log.h"
#include "fake_i2c.h"
#include "unity.h"

#define REG_CALIB     (0x88U)
#define REG_ID        (0xD0U)
#define REG_STATUS    (0xF3U)
#define REG_CTRL_MEAS (0xF4U)
#define REG_CONFIG    (0xF5U)
#define REG_DATA      (0xF7U)

#define CTRL_MEAS_SLEEP      (0x24U) /* x1/x1, sleep */
#define CTRL_MEAS_FORCED     (0x25U) /* x1/x1, forced */
#define CTRL_MEAS_FORCED_ALT (0x26U) /* x1/x1, mode 10: forced as well (table 10) */
#define STATUS_MEASURING     (0x08U)
#define STATUS_IM_UPDATE     (0x01U)

/* Offsets of dig_T1 and dig_P1 in the calibration block (table 17). */
#define CALIB_OFFSET_T1 (0U)
#define CALIB_OFFSET_P1 (6U)

#define TEST_ADDR       (0x76U)
#define TEST_SCL_HZ     (100000U)
#define TEST_TIMEOUT_MS (37) /* Unusual on purpose: a hard-coded timeout in the driver would not match. */

/* Transfers of a successful bmp280_init(): id, calibration, two writes, read-back. */
#define INIT_TRANSFERS (5U)

/* A code the driver never creates itself, so seeing it proves the bus error was passed on unchanged. */
#define BUS_ERROR (ESP_ERR_TIMEOUT)

/* Calibration of the project's BMP280 (2026-12-03) as the bytes on the wire, LSB first. */
static const uint8_t s_calib_bytes[24] = {
    0x54, 0x6F, /* T1 =  28500 */
    0x59, 0x66, /* T2 =  26201 */
    0x32, 0x00, /* T3 =     50 */
    0x91, 0x8F, /* P1 =  36753 */
    0xAB, 0xD6, /* P2 = -10581 */
    0xD0, 0x0B, /* P3 =   3024 */
    0x65, 0x1E, /* P4 =   7781 */
    0x9C, 0xFF, /* P5 =   -100 */
    0xF9, 0xFF, /* P6 =     -7 */
    0x8C, 0x3C, /* P7 =  15500 */
    0xF8, 0xC6, /* P8 = -14600 */
    0x70, 0x17, /* P9 =   6000 */
};

static bmp280_t s_sensor;
static bmp280_config_t s_cfg;

/* Log text printed since the last reset, so a test can check a required message. */
static char s_log[512];
static size_t s_log_len;

static int capture_log(const char *format, va_list args)
{
    va_list copy;

    va_copy(copy, args);
    const int len = vsnprintf(&s_log[s_log_len], sizeof(s_log) - s_log_len, format, copy);
    va_end(copy);
    if (len > 0) {
        s_log_len += (size_t)len;
        if (s_log_len >= sizeof(s_log)) {
            s_log_len = sizeof(s_log) - 1U; /* Truncated: the rest of the log is dropped. */
        }
    }

    return vprintf(format, args);
}

void setUp(void)
{
    fake_i2c_reset();
    fake_i2c_set_reg(REG_ID, 0x58U);
    fake_i2c_set_regs(REG_CALIB, s_calib_bytes, sizeof(s_calib_bytes));

    s_log[0] = '\0';
    s_log_len = 0U;

    /* Garbage like in an uninitialised instance: bmp280_init() must not use or keep an old handle. */
    memset(&s_sensor, 0xA5, sizeof(s_sensor));
    s_cfg = (bmp280_config_t){
        .bus = fake_i2c_bus(), .addr = TEST_ADDR, .scl_speed_hz = TEST_SCL_HZ, .timeout_ms = TEST_TIMEOUT_MS};
}

/* Handles and buffers were valid, and every transfer used the caller's timeout. */
/* Verifies: SRS-BMP-006 (timeout argument only, not that the hardware respects it) */
static void check_bus_use(void)
{
    TEST_ASSERT_EQUAL_UINT32(0U, fake_i2c_misuse_count());
    TEST_ASSERT_EQUAL_UINT32(0U, fake_i2c_count_other_timeouts(TEST_TIMEOUT_MS));
}

void tearDown(void)
{
    check_bus_use();
}

/* Start again inside a test. The reset clears the counters, so they are checked first. */
static void restart(void)
{
    check_bus_use();
    setUp();
}

/* bmp280_init() must fail with @p expected and leave nothing attached. */
static void assert_init_fails_detached(esp_err_t expected)
{
    TEST_ASSERT_EQUAL_HEX32(expected, bmp280_init(&s_sensor, &s_cfg));
    TEST_ASSERT_NULL(s_sensor.dev);
    TEST_ASSERT_EQUAL_UINT32(1U, fake_i2c_add_count());
    TEST_ASSERT_EQUAL_UINT32(0U, fake_i2c_attached_count());
}

static void init_ok(void)
{
    TEST_ASSERT_EQUAL_HEX32(ESP_OK, bmp280_init(&s_sensor, &s_cfg));
}

/* Verifies: SRS-BMP-001, SRS-BMP-002, SRS-BMP-003, SRS-BMP-012 */
static void test_init_reads_calibration_and_writes_settings(void)
{
    init_ok();

    TEST_ASSERT_NOT_NULL(s_sensor.dev);
    TEST_ASSERT_EQUAL_UINT32(1U, fake_i2c_attached_count());
    TEST_ASSERT_EQUAL_UINT32(INIT_TRANSFERS, fake_i2c_transfer_count());

    const i2c_device_config_t dev_cfg = fake_i2c_device_config();
    TEST_ASSERT_EQUAL_HEX16(TEST_ADDR, dev_cfg.device_address);
    TEST_ASSERT_EQUAL_UINT32(TEST_SCL_HZ, dev_cfg.scl_speed_hz);
    TEST_ASSERT_EQUAL(I2C_ADDR_BIT_LEN_7, dev_cfg.dev_addr_length);
    TEST_ASSERT_EQUAL_UINT32(0U, dev_cfg.flags.disable_ack_check); /* Else a missing sensor gives no error. */

    TEST_ASSERT_EQUAL_UINT16(28500U, s_sensor.calib.dig_t1);
    TEST_ASSERT_EQUAL_INT16(26201, s_sensor.calib.dig_t2);
    TEST_ASSERT_EQUAL_INT16(50, s_sensor.calib.dig_t3);
    TEST_ASSERT_EQUAL_UINT16(36753U, s_sensor.calib.dig_p1);
    TEST_ASSERT_EQUAL_INT16(-10581, s_sensor.calib.dig_p2);
    TEST_ASSERT_EQUAL_INT16(3024, s_sensor.calib.dig_p3);
    TEST_ASSERT_EQUAL_INT16(7781, s_sensor.calib.dig_p4);
    TEST_ASSERT_EQUAL_INT16(-100, s_sensor.calib.dig_p5);
    TEST_ASSERT_EQUAL_INT16(-7, s_sensor.calib.dig_p6);
    TEST_ASSERT_EQUAL_INT16(15500, s_sensor.calib.dig_p7);
    TEST_ASSERT_EQUAL_INT16(-14600, s_sensor.calib.dig_p8);
    TEST_ASSERT_EQUAL_INT16(6000, s_sensor.calib.dig_p9);

    /* Sleep first, then config: config writes may be ignored in normal mode (datasheet 4.3.5). */
    TEST_ASSERT_EQUAL_UINT32(2U, fake_i2c_write_count());
    TEST_ASSERT_EQUAL_HEX8(REG_CTRL_MEAS, fake_i2c_get_write(0U).reg);
    TEST_ASSERT_EQUAL_HEX8(CTRL_MEAS_SLEEP, fake_i2c_get_write(0U).value);
    TEST_ASSERT_EQUAL_HEX8(REG_CONFIG, fake_i2c_get_write(1U).reg);
    TEST_ASSERT_EQUAL_HEX8(0x00U, fake_i2c_get_write(1U).value);
}

/* Verifies: SRS-BMP-001, SRS-BMP-004 */
static void test_init_rejects_other_chip_ids(void)
{
    static const uint8_t ids[] = {0x60U /* BME280 */, 0x00U, 0xFFU};

    for (size_t i = 0U; i < sizeof(ids); i++) {
        restart();
        fake_i2c_set_reg(REG_ID, ids[i]);
        assert_init_fails_detached(ESP_ERR_NOT_SUPPORTED);
        TEST_ASSERT_EQUAL_UINT32(0U, fake_i2c_write_count()); /* Never write to an unknown device. */
    }
}

/* Verifies: SRS-BMP-002, SRS-BMP-004 */
static void test_init_rejects_zero_calibration(void)
{
    static const uint8_t offsets[] = {CALIB_OFFSET_T1, CALIB_OFFSET_P1};
    static const uint8_t zero[2] = {0};

    for (size_t i = 0U; i < sizeof(offsets); i++) {
        restart();
        fake_i2c_set_regs((uint8_t)(REG_CALIB + offsets[i]), zero, sizeof(zero));
        assert_init_fails_detached(ESP_ERR_INVALID_RESPONSE);
        TEST_ASSERT_EQUAL_UINT32(0U, fake_i2c_write_count());
    }
}

/* Verifies: SRS-BMP-001 */
static void test_init_logs_bme280_by_name(void)
{
    fake_i2c_set_reg(REG_ID, 0x60U);
    assert_init_fails_detached(ESP_ERR_NOT_SUPPORTED);
    TEST_ASSERT_NOT_NULL(strstr(s_log, "BME280 found"));

    restart();
    fake_i2c_set_reg(REG_ID, 0x61U);
    assert_init_fails_detached(ESP_ERR_NOT_SUPPORTED);
    TEST_ASSERT_NOT_NULL(strstr(s_log, "unknown chip_id=0x61"));
}

/* Each register alone, so a comparison that checks only one of them is noticed. */
/* Verifies: SRS-BMP-003, SRS-BMP-004 */
static void test_init_rejects_settings_readback_mismatch(void)
{
    fake_i2c_stick_reg(REG_CTRL_MEAS, 0x00U);
    assert_init_fails_detached(ESP_ERR_INVALID_RESPONSE);

    restart();
    fake_i2c_stick_reg(REG_CONFIG, 0x10U);
    assert_init_fails_detached(ESP_ERR_INVALID_RESPONSE);
}

/* Verifies: SRS-BMP-004 */
static void test_init_passes_on_error_of_every_transfer(void)
{
    for (uint32_t nth = 1U; nth <= INIT_TRANSFERS; nth++) {
        restart();
        fake_i2c_fail_transfer(nth, BUS_ERROR);
        assert_init_fails_detached(BUS_ERROR);
        TEST_ASSERT_EQUAL_UINT32(nth, fake_i2c_transfer_count()); /* Stops at the first error. */
    }
}

/* Verifies: SRS-BMP-004 */
static void test_init_add_device_failure(void)
{
    fake_i2c_fail_add_device(ESP_ERR_NO_MEM);

    TEST_ASSERT_EQUAL_HEX32(ESP_ERR_NO_MEM, bmp280_init(&s_sensor, &s_cfg));
    TEST_ASSERT_NULL(s_sensor.dev);
    TEST_ASSERT_EQUAL_UINT32(0U, fake_i2c_transfer_count());
}

/*
 * The first error is the useful one; a failing clean-up must not replace it. The device stays on the bus in this case:
 * the driver can only report it.
 */
/* Verifies: SRS-BMP-004 */
static void test_init_keeps_first_error_when_remove_fails(void)
{
    fake_i2c_fail_transfer(1U, BUS_ERROR);
    fake_i2c_fail_rm_device(ESP_ERR_INVALID_STATE);

    TEST_ASSERT_EQUAL_HEX32(BUS_ERROR, bmp280_init(&s_sensor, &s_cfg));
    TEST_ASSERT_NULL(s_sensor.dev);
    TEST_ASSERT_EQUAL_UINT32(1U, fake_i2c_attached_count());
    TEST_ASSERT_NOT_NULL(strstr(s_log, "remove device failed"));
}

/* Verifies: SRS-BMP-004 */
static void test_init_succeeds_after_failed_init(void)
{
    fake_i2c_fail_transfer(1U, BUS_ERROR);
    assert_init_fails_detached(BUS_ERROR);

    init_ok();
    TEST_ASSERT_EQUAL_UINT32(1U, fake_i2c_attached_count());
}

/* Verifies: SRS-BMP-005 */
static void test_null_arguments_are_rejected(void)
{
    bmp280_raw_t raw = {0};
    bmp280_measurement_t out = {0};

    TEST_ASSERT_EQUAL_HEX32(ESP_ERR_INVALID_ARG, bmp280_init(NULL, &s_cfg));
    TEST_ASSERT_EQUAL_HEX32(ESP_ERR_INVALID_ARG, bmp280_init(&s_sensor, NULL));
    TEST_ASSERT_NULL(s_sensor.dev);

    restart();
    s_cfg.bus = NULL;
    TEST_ASSERT_EQUAL_HEX32(ESP_ERR_INVALID_ARG, bmp280_init(&s_sensor, &s_cfg));
    TEST_ASSERT_NULL(s_sensor.dev);
    TEST_ASSERT_EQUAL_UINT32(0U, fake_i2c_add_count());

    s_cfg.bus = fake_i2c_bus();
    init_ok();
    const uint32_t transfers = fake_i2c_transfer_count();

    TEST_ASSERT_EQUAL_HEX32(ESP_ERR_INVALID_ARG, bmp280_start_measurement(NULL));
    TEST_ASSERT_EQUAL_HEX32(ESP_ERR_INVALID_ARG, bmp280_read_raw(NULL, &raw));
    TEST_ASSERT_EQUAL_HEX32(ESP_ERR_INVALID_ARG, bmp280_read_raw(&s_sensor, NULL));
    TEST_ASSERT_EQUAL_HEX32(ESP_ERR_INVALID_ARG, bmp280_compensate(NULL, &raw, &out));
    TEST_ASSERT_EQUAL_HEX32(ESP_ERR_INVALID_ARG, bmp280_compensate(&s_sensor, NULL, &out));
    TEST_ASSERT_EQUAL_HEX32(ESP_ERR_INVALID_ARG, bmp280_compensate(&s_sensor, &raw, NULL));
    TEST_ASSERT_EQUAL_UINT32(transfers, fake_i2c_transfer_count());
}

/* Verifies: SRS-BMP-005 */
static void test_calls_without_init_are_rejected(void)
{
    bmp280_raw_t raw = {0};
    bmp280_measurement_t out = {0};

    s_sensor = (bmp280_t){0};
    TEST_ASSERT_EQUAL_HEX32(ESP_ERR_INVALID_STATE, bmp280_start_measurement(&s_sensor));
    TEST_ASSERT_EQUAL_HEX32(ESP_ERR_INVALID_STATE, bmp280_read_raw(&s_sensor, &raw));
    TEST_ASSERT_EQUAL_HEX32(ESP_ERR_INVALID_STATE, bmp280_compensate(&s_sensor, &raw, &out));
    TEST_ASSERT_EQUAL_UINT32(0U, fake_i2c_transfer_count());
}

/* Verifies: SRS-BMP-007 */
static void test_start_writes_forced_mode_once(void)
{
    init_ok();
    TEST_ASSERT_EQUAL_HEX32(ESP_OK, bmp280_start_measurement(&s_sensor));

    TEST_ASSERT_EQUAL_UINT32(INIT_TRANSFERS + 1U, fake_i2c_transfer_count());
    TEST_ASSERT_EQUAL_UINT32(3U, fake_i2c_write_count());
    TEST_ASSERT_EQUAL_HEX8(REG_CTRL_MEAS, fake_i2c_get_write(2U).reg);
    TEST_ASSERT_EQUAL_HEX8(CTRL_MEAS_FORCED, fake_i2c_get_write(2U).value);

    fake_i2c_fail_transfer(INIT_TRANSFERS + 2U, BUS_ERROR);
    TEST_ASSERT_EQUAL_HEX32(BUS_ERROR, bmp280_start_measurement(&s_sensor));
}

/* bmp280_read_raw() must fail with @p expected, use @p transfers transfers and leave the output unchanged. */
static void assert_read_raw_fails(esp_err_t expected, uint32_t transfers)
{
    bmp280_raw_t raw = {.adc_p = 11, .adc_t = 22};
    const uint32_t before = fake_i2c_transfer_count();

    TEST_ASSERT_EQUAL_HEX32(expected, bmp280_read_raw(&s_sensor, &raw));
    TEST_ASSERT_EQUAL_INT32(11, raw.adc_p);
    TEST_ASSERT_EQUAL_INT32(22, raw.adc_t);
    TEST_ASSERT_EQUAL_UINT32(before + transfers, fake_i2c_transfer_count());
}

/* Verifies: SRS-BMP-008 */
static void test_read_raw_waits_for_sleep_and_not_measuring(void)
{
    /* 0x61020 and 0x82595; the low nibble of each xlsb byte is unused and must be dropped. */
    static const uint8_t data[6] = {0x61, 0x02, 0x0F, 0x82, 0x59, 0x5F};
    bmp280_raw_t raw = {0};

    init_ok();
    fake_i2c_set_regs(REG_DATA, data, sizeof(data));
    TEST_ASSERT_EQUAL_HEX32(ESP_OK, bmp280_start_measurement(&s_sensor));

    /* Started, "measuring" not set yet: only the mode bits show that it is not finished. */
    assert_read_raw_fails(ESP_ERR_NOT_FINISHED, 1U);

    fake_i2c_set_reg(REG_STATUS, STATUS_MEASURING);
    assert_read_raw_fails(ESP_ERR_NOT_FINISHED, 1U);

    fake_i2c_set_reg(REG_CTRL_MEAS, CTRL_MEAS_SLEEP); /* Asleep but still measuring. */
    assert_read_raw_fails(ESP_ERR_NOT_FINISHED, 1U);

    fake_i2c_set_reg(REG_STATUS, 0x00U);
    fake_i2c_set_reg(REG_CTRL_MEAS, CTRL_MEAS_FORCED_ALT);
    assert_read_raw_fails(ESP_ERR_NOT_FINISHED, 1U);

    /* Finished. im_update belongs to the calibration copy, not to the measurement, and must be ignored. */
    fake_i2c_set_reg(REG_CTRL_MEAS, CTRL_MEAS_SLEEP);
    fake_i2c_set_reg(REG_STATUS, STATUS_IM_UPDATE);
    const uint32_t before = fake_i2c_transfer_count();
    TEST_ASSERT_EQUAL_HEX32(ESP_OK, bmp280_read_raw(&s_sensor, &raw));
    /* State, then all six data bytes in one burst: two data transfers could mix two conversions (datasheet 3.9). */
    TEST_ASSERT_EQUAL_UINT32(before + 2U, fake_i2c_transfer_count());
    TEST_ASSERT_EQUAL_INT32(0x61020, raw.adc_p);
    TEST_ASSERT_EQUAL_INT32(0x82595, raw.adc_t);
}

/* Verifies: SRS-BMP-009 */
static void test_read_raw_detects_lost_settings(void)
{
    /* Reset value, only one of the two oversampling fields left, all ones. */
    static const uint8_t values[] = {0x00U, 0x20U, 0x04U, 0xFFU};

    init_ok();
    for (size_t i = 0U; i < sizeof(values); i++) {
        fake_i2c_set_reg(REG_CTRL_MEAS, values[i]);
        assert_read_raw_fails(ESP_ERR_INVALID_RESPONSE, 1U);
    }

    /* The next start writes the fields again. */
    TEST_ASSERT_EQUAL_HEX32(ESP_OK, bmp280_start_measurement(&s_sensor));
    assert_read_raw_fails(ESP_ERR_NOT_FINISHED, 1U);
}

/* Verifies: SRS-BMP-008 */
static void test_read_raw_passes_on_bus_errors(void)
{
    init_ok();
    fake_i2c_fail_transfer(INIT_TRANSFERS + 1U, BUS_ERROR); /* Status read. */
    assert_read_raw_fails(BUS_ERROR, 1U);

    fake_i2c_fail_transfer(INIT_TRANSFERS + 3U, BUS_ERROR); /* Status read succeeds, data read fails. */
    assert_read_raw_fails(BUS_ERROR, 2U);
}

/* Verifies: SRS-BMP-011 */
static void test_compensate_maps_invalid_pressure_to_error(void)
{
    const bmp280_raw_t good = {.adc_p = 397344, .adc_t = 533904}; /* Board sample, 2026-12-02. */
    const bmp280_raw_t bad = {.adc_p = 0xFFFFF, .adc_t = 533904}; /* Pressure formula gives a negative result. */
    bmp280_measurement_t out = {.temp_centi_c = 11, .press_q24_8_pa = 22U};

    init_ok();
    TEST_ASSERT_EQUAL_HEX32(ESP_ERR_INVALID_RESPONSE, bmp280_compensate(&s_sensor, &bad, &out));
    TEST_ASSERT_EQUAL_INT32(11, out.temp_centi_c);
    TEST_ASSERT_EQUAL_UINT32(22U, out.press_q24_8_pa);

    /* Expected values: see test/bmp280_compensate_qemu. */
    TEST_ASSERT_EQUAL_HEX32(ESP_OK, bmp280_compensate(&s_sensor, &good, &out));
    TEST_ASSERT_EQUAL_INT32(2434, out.temp_centi_c);
    TEST_ASSERT_EQUAL_UINT32(22873965U, out.press_q24_8_pa);
}

void app_main(void)
{
    (void)esp_log_set_vprintf(capture_log);

    UNITY_BEGIN();
    RUN_TEST(test_init_reads_calibration_and_writes_settings);
    RUN_TEST(test_init_rejects_other_chip_ids);
    RUN_TEST(test_init_logs_bme280_by_name);
    RUN_TEST(test_init_rejects_zero_calibration);
    RUN_TEST(test_init_rejects_settings_readback_mismatch);
    RUN_TEST(test_init_passes_on_error_of_every_transfer);
    RUN_TEST(test_init_add_device_failure);
    RUN_TEST(test_init_keeps_first_error_when_remove_fails);
    RUN_TEST(test_init_succeeds_after_failed_init);
    RUN_TEST(test_null_arguments_are_rejected);
    RUN_TEST(test_calls_without_init_are_rejected);
    RUN_TEST(test_start_writes_forced_mode_once);
    RUN_TEST(test_read_raw_waits_for_sleep_and_not_measuring);
    RUN_TEST(test_read_raw_detects_lost_settings);
    RUN_TEST(test_read_raw_passes_on_bus_errors);
    RUN_TEST(test_compensate_maps_invalid_pressure_to_error);
    (void)UNITY_END();
}
