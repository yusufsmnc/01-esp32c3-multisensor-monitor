/**
 * @file test_mpu6500_driver.c
 * @brief Unity tests for mpu6500.c on a simulated I2C bus (fake_i2c), run in QEMU (esp32c3).
 *
 * Register addresses and values are written out here from the register map (RM-MPU-6500A rev. 2.1) instead of being
 * shared with the driver, so a wrong constant in the driver makes a test fail.
 */
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "esp_log.h"
#include "fake_i2c.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "mpu6500.h"
#include "unity.h"

#define REG_SETTINGS     (0x19U) /* SMPLRT_DIV, CONFIG, GYRO_CONFIG, ACCEL_CONFIG, ACCEL_CONFIG2 */
#define REG_GYRO_CONFIG  (0x1BU)
#define REG_ACCEL_CONFIG (0x1CU)
#define REG_DATA         (0x3BU)
#define REG_GYRO_DATA    (0x43U)
#define REG_PWR_MGMT_1   (0x6BU)
#define REG_WHO_AM_I     (0x75U)

#define SETTINGS_COUNT (5U)

/* Content of every register before init: an earlier firmware may have left any value. Differs from all values written.
 */
#define REG_LEFTOVER (0xA5U)

#define TEST_ADDR       (0x69U) /* Not the address of the project's board, so a fixed address would not match. */
#define TEST_SCL_HZ     (100000U)
#define TEST_TIMEOUT_MS (37) /* Unusual on purpose: a hard-coded timeout in the driver would not match. */

/*
 * Transfers of a successful mpu6500_init(), in this order:
 * 1 WHO_AM_I; 2..8 power and settings writes; 9, 10 read-back; 11..18 clearing writes; 19..21 read-back;
 * 22 accelerometer offsets.
 */
#define INIT_TRANSFERS         (22U)
#define LAST_TRANSFER_IDENTITY (1U)
#define LAST_TRANSFER_SETTINGS (10U)
#define LAST_TRANSFER_CLEARING (21U)
/* Transfers of one mpu6500_read_raw(): data, settings. */
#define READ_TRANSFERS (2U)

/* A code the driver never creates itself, so seeing it proves the bus error was passed on unchanged. */
#define BUS_ERROR (ESP_ERR_TIMEOUT)

/* Every register init must write, with its value for 8 g and 1000 deg/s (RM 4.3 to 4.8, 4.11, 4.33 to 4.35). */
static const fake_i2c_write_t s_init_writes[] = {
    {0x6BU, 0x01U}, /* PWR_MGMT_1: awake, best clock */
    {0x6CU, 0x00U}, /* PWR_MGMT_2: all axes on */
    {0x19U, 0x09U}, /* SMPLRT_DIV: 100 Hz */
    {0x1AU, 0x03U}, /* CONFIG: 41 Hz */
    {0x1BU, 0x10U}, /* GYRO_CONFIG: 1000 deg/s */
    {0x1CU, 0x10U}, /* ACCEL_CONFIG: 8 g */
    {0x1DU, 0x03U}, /* ACCEL_CONFIG2: 41 Hz */
    {0x6AU, 0x00U}, /* USER_CTRL */
    {0x23U, 0x00U}, /* FIFO_EN */
    {0x13U, 0x00U}, /* XG_OFFSET_H .. ZG_OFFSET_L */
    {0x14U, 0x00U}, {0x15U, 0x00U}, {0x16U, 0x00U}, {0x17U, 0x00U}, {0x18U, 0x00U},
};
#define INIT_WRITES (sizeof(s_init_writes) / sizeof(s_init_writes[0]))

static mpu6500_t s_sensor;
static mpu6500_config_t s_cfg;

/* Log text printed since the last reset, so a test can check a required message. */
static char s_log[2048];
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
    static uint8_t leftovers[256];

    memset(leftovers, REG_LEFTOVER, sizeof(leftovers));
    fake_i2c_reset();
    fake_i2c_set_regs(0U, leftovers, sizeof(leftovers));
    fake_i2c_set_reg(REG_WHO_AM_I, 0x70U);

    s_log[0] = '\0';
    s_log_len = 0U;

    /* Garbage like in an uninitialised instance: mpu6500_init() must not use or keep an old handle or offset. */
    memset(&s_sensor, 0xA5, sizeof(s_sensor));
    s_cfg = (mpu6500_config_t){.bus = fake_i2c_bus(),
                               .addr = TEST_ADDR,
                               .scl_speed_hz = TEST_SCL_HZ,
                               .timeout_ms = TEST_TIMEOUT_MS,
                               .accel_range = MPU6500_ACCEL_RANGE_8G,
                               .gyro_range = MPU6500_GYRO_RANGE_1000DPS};
}

/* Handles and buffers were valid, and every transfer used the caller's timeout. */
/* Verifies: SRS-MPU-007 (timeout argument only, not that the hardware respects it) */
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

/* mpu6500_init() must fail with @p expected and leave nothing attached. */
static void assert_init_fails_detached(esp_err_t expected)
{
    TEST_ASSERT_EQUAL_HEX32(expected, mpu6500_init(&s_sensor, &s_cfg));
    TEST_ASSERT_NULL(s_sensor.dev);
    TEST_ASSERT_EQUAL_UINT32(1U, fake_i2c_add_count());
    TEST_ASSERT_EQUAL_UINT32(0U, fake_i2c_attached_count());
}

static void init_ok(void)
{
    TEST_ASSERT_EQUAL_HEX32(ESP_OK, mpu6500_init(&s_sensor, &s_cfg));
}

/* Value of the only write to @p reg; fails if there was none or more than one. */
static uint8_t written_value(uint8_t reg)
{
    uint32_t found = 0U;
    uint8_t value = 0U;

    for (uint32_t i = 0U; i < fake_i2c_write_count(); i++) {
        const fake_i2c_write_t write = fake_i2c_get_write(i);

        if (write.reg == reg) {
            value = write.value;
            found++;
        }
    }
    TEST_ASSERT_EQUAL_UINT32_MESSAGE(1U, found, "register not written exactly once");

    return value;
}

/* Verifies: SRS-MPU-001, SRS-MPU-012 */
static void test_init_attaches_with_the_callers_configuration(void)
{
    init_ok();

    TEST_ASSERT_NOT_NULL(s_sensor.dev);
    TEST_ASSERT_EQUAL_UINT32(1U, fake_i2c_attached_count());
    TEST_ASSERT_EQUAL_HEX8(0x70U, s_sensor.who_am_i);

    const i2c_device_config_t dev_cfg = fake_i2c_device_config();
    TEST_ASSERT_EQUAL_HEX16(TEST_ADDR, dev_cfg.device_address);
    TEST_ASSERT_EQUAL_UINT32(TEST_SCL_HZ, dev_cfg.scl_speed_hz);
    TEST_ASSERT_EQUAL(I2C_ADDR_BIT_LEN_7, dev_cfg.dev_addr_length);
    TEST_ASSERT_EQUAL_UINT32(0U, dev_cfg.flags.disable_ack_check); /* Else a missing sensor gives no error. */
}

/* The count of writes also proves that nothing else is written, e.g. the accelerometer offsets 0x77..0x7E. */
/* Verifies: SRS-MPU-002, SRS-MPU-003, SRS-MPU-016, SRS-MPU-017 */
static void test_init_writes_all_registers_over_leftovers(void)
{
    init_ok();

    TEST_ASSERT_EQUAL_UINT32(INIT_TRANSFERS, fake_i2c_transfer_count());
    TEST_ASSERT_EQUAL_UINT32(INIT_WRITES, fake_i2c_write_count());
    /* Wake the sensor before anything else is written. */
    TEST_ASSERT_EQUAL_HEX8(REG_PWR_MGMT_1, fake_i2c_get_write(0U).reg);
    for (size_t i = 0U; i < INIT_WRITES; i++) {
        TEST_ASSERT_EQUAL_HEX8(s_init_writes[i].value, written_value(s_init_writes[i].reg));
    }
}

/* X 0x77, Y 0x7A, Z 0x7D, high byte first (RM 4.39); 0x79 and 0x7C do not belong to an axis. */
/* Verifies: SRS-MPU-017 */
static void test_init_logs_accel_offsets(void)
{
    static const uint8_t offsets[8] = {0x11, 0x12, 0xEE, 0x21, 0x22, 0xEE, 0x31, 0x32};

    fake_i2c_set_regs(0x77U, offsets, sizeof(offsets));
    init_ok();
    TEST_ASSERT_NOT_NULL(strstr(s_log, "accel offset registers x=0x1112 y=0x2122 z=0x3132"));
}

/* Full-scale codes 0..3 in bits 4:3 (RM 4.6, 4.7). The two ranges run in opposite directions: an exchange would show.
 */
/* Each range is also used by mpu6500_convert(): one raw value, 16384 and 13100 counts, at every sensitivity. */
/* Verifies: SRS-MPU-003, SRS-MPU-010 */
static void test_init_writes_every_range(void)
{
    static const int32_t accel_mg[] = {1000, 2000, 4000, 8000};           /* 16384, 8192, 4096, 2048 counts/g */
    static const int32_t gyro_centi_dps[] = {10000, 20000, 39939, 79878}; /* 131, 65.5, 32.8, 16.4 counts/(deg/s) */
    const mpu6500_raw_t raw = {.accel_x = 16384, .gyro_x = 13100};
    static const uint8_t codes[] = {0x00U, 0x08U, 0x10U, 0x18U};
    static const mpu6500_accel_range_t accel[] = {MPU6500_ACCEL_RANGE_2G, MPU6500_ACCEL_RANGE_4G,
                                                  MPU6500_ACCEL_RANGE_8G, MPU6500_ACCEL_RANGE_16G};
    static const mpu6500_gyro_range_t gyro[] = {MPU6500_GYRO_RANGE_250DPS, MPU6500_GYRO_RANGE_500DPS,
                                                MPU6500_GYRO_RANGE_1000DPS, MPU6500_GYRO_RANGE_2000DPS};

    for (size_t i = 0U; i < sizeof(codes); i++) {
        const size_t j = (sizeof(codes) - 1U) - i;

        restart();
        s_cfg.accel_range = accel[i];
        s_cfg.gyro_range = gyro[j];
        init_ok();
        TEST_ASSERT_EQUAL_HEX8(codes[i], written_value(REG_ACCEL_CONFIG));
        TEST_ASSERT_EQUAL_HEX8(codes[j], written_value(REG_GYRO_CONFIG));

        mpu6500_sample_t sample = {0};
        TEST_ASSERT_EQUAL_HEX32(ESP_OK, mpu6500_convert(&s_sensor, &raw, &sample));
        TEST_ASSERT_EQUAL_INT32(accel_mg[i], sample.accel_x_mg);
        TEST_ASSERT_EQUAL_INT32(gyro_centi_dps[j], sample.gyro_x_centi_dps);
    }
}

/* Verifies: SRS-MPU-003 */
static void test_init_rejects_unknown_range_before_bus_use(void)
{
    s_cfg.accel_range = (mpu6500_accel_range_t)4;
    TEST_ASSERT_EQUAL_HEX32(ESP_ERR_INVALID_ARG, mpu6500_init(&s_sensor, &s_cfg));
    TEST_ASSERT_NULL(s_sensor.dev);
    TEST_ASSERT_EQUAL_UINT32(0U, fake_i2c_add_count());

    restart();
    s_cfg.gyro_range = (mpu6500_gyro_range_t)4;
    TEST_ASSERT_EQUAL_HEX32(ESP_ERR_INVALID_ARG, mpu6500_init(&s_sensor, &s_cfg));
    TEST_ASSERT_NULL(s_sensor.dev);
    TEST_ASSERT_EQUAL_UINT32(0U, fake_i2c_add_count());
}

/* Verifies: SRS-MPU-001, SRS-MPU-005 */
static void test_init_rejects_other_ids(void)
{
    static const uint8_t ids[] = {0x68U /* MPU-6050 */, 0x71U /* MPU-9250 */, 0x00U, 0xFFU};

    for (size_t i = 0U; i < sizeof(ids); i++) {
        char expected[40];

        restart();
        fake_i2c_set_reg(REG_WHO_AM_I, ids[i]);
        assert_init_fails_detached(ESP_ERR_NOT_SUPPORTED);
        TEST_ASSERT_EQUAL_UINT32(0U, fake_i2c_write_count()); /* Never write to an unknown device. */

        (void)snprintf(expected, sizeof(expected), "unknown who_am_i=0x%02x", (unsigned)ids[i]);
        TEST_ASSERT_NOT_NULL(strstr(s_log, expected));
    }
}

/* Every register alone, with one wrong bit at either end, so a comparison that leaves one out is noticed. */
/* Verifies: SRS-MPU-004, SRS-MPU-005, SRS-MPU-016 */
static void test_init_rejects_readback_mismatch_of_every_register(void)
{
    static const uint8_t wrong_bits[] = {0x01U, 0x80U};

    for (size_t i = 0U; i < INIT_WRITES; i++) {
        for (size_t b = 0U; b < sizeof(wrong_bits); b++) {
            restart();
            fake_i2c_stick_reg(s_init_writes[i].reg, (uint8_t)(s_init_writes[i].value ^ wrong_bits[b]));
            assert_init_fails_detached(ESP_ERR_INVALID_RESPONSE);
            TEST_ASSERT_NOT_NULL(strstr(s_log, "match=0"));
        }
    }
}

/* Verifies: SRS-MPU-005, SRS-MPU-017 */
static void test_init_passes_on_error_of_every_transfer(void)
{
    for (uint32_t nth = 1U; nth <= INIT_TRANSFERS; nth++) {
        const char *step = "accel offset read failed";

        if (nth <= LAST_TRANSFER_IDENTITY) {
            step = "who_am_i read failed";
        } else if (nth <= LAST_TRANSFER_SETTINGS) {
            step = "configure failed";
        } else if (nth <= LAST_TRANSFER_CLEARING) {
            step = "clear leftovers failed";
        } else {
            /* Keep the initial value. */
        }

        restart();
        fake_i2c_fail_transfer(nth, BUS_ERROR);
        assert_init_fails_detached(BUS_ERROR);
        TEST_ASSERT_EQUAL_UINT32(nth, fake_i2c_transfer_count()); /* Stops at the first error. */
        TEST_ASSERT_NOT_NULL(strstr(s_log, step));

        init_ok(); /* Works again. */
        TEST_ASSERT_EQUAL_UINT32(1U, fake_i2c_attached_count());
    }
}

/* Verifies: SRS-MPU-005 */
static void test_init_add_device_failure(void)
{
    fake_i2c_fail_add_device(ESP_ERR_NO_MEM);

    TEST_ASSERT_EQUAL_HEX32(ESP_ERR_NO_MEM, mpu6500_init(&s_sensor, &s_cfg));
    TEST_ASSERT_NULL(s_sensor.dev);
    TEST_ASSERT_EQUAL_UINT32(0U, fake_i2c_transfer_count());
}

/*
 * The first error is the useful one; a failing clean-up must not replace it. The device stays on the bus in this case:
 * the driver can only report it.
 */
/* Verifies: SRS-MPU-005 */
static void test_init_keeps_first_error_when_remove_fails(void)
{
    fake_i2c_fail_transfer(1U, BUS_ERROR);
    fake_i2c_fail_rm_device(ESP_ERR_INVALID_STATE);

    TEST_ASSERT_EQUAL_HEX32(BUS_ERROR, mpu6500_init(&s_sensor, &s_cfg));
    TEST_ASSERT_NULL(s_sensor.dev);
    TEST_ASSERT_EQUAL_UINT32(1U, fake_i2c_attached_count());
    TEST_ASSERT_NOT_NULL(strstr(s_log, "remove device failed"));
}

/* Verifies: SRS-MPU-006 */
static void test_null_arguments_are_rejected(void)
{
    const mpu6500_gyro_calib_config_t calib_cfg = {
        .samples = 1U, .max_spread_centi_dps = 100, .max_offset_centi_dps = 2000};
    mpu6500_raw_t raw = {0};
    mpu6500_sample_t sample = {0};

    TEST_ASSERT_EQUAL_HEX32(ESP_ERR_INVALID_ARG, mpu6500_init(NULL, &s_cfg));
    TEST_ASSERT_EQUAL_HEX32(ESP_ERR_INVALID_ARG, mpu6500_init(&s_sensor, NULL));
    TEST_ASSERT_NULL(s_sensor.dev);

    restart();
    s_cfg.bus = NULL;
    TEST_ASSERT_EQUAL_HEX32(ESP_ERR_INVALID_ARG, mpu6500_init(&s_sensor, &s_cfg));
    TEST_ASSERT_NULL(s_sensor.dev);
    TEST_ASSERT_EQUAL_UINT32(0U, fake_i2c_add_count());

    s_cfg.bus = fake_i2c_bus();
    init_ok();
    const uint32_t transfers = fake_i2c_transfer_count();

    TEST_ASSERT_EQUAL_HEX32(ESP_ERR_INVALID_ARG, mpu6500_read_raw(NULL, &raw));
    TEST_ASSERT_EQUAL_HEX32(ESP_ERR_INVALID_ARG, mpu6500_read_raw(&s_sensor, NULL));
    TEST_ASSERT_EQUAL_HEX32(ESP_ERR_INVALID_ARG, mpu6500_calibrate_gyro(NULL, &calib_cfg));
    TEST_ASSERT_EQUAL_HEX32(ESP_ERR_INVALID_ARG, mpu6500_calibrate_gyro(&s_sensor, NULL));
    TEST_ASSERT_EQUAL_HEX32(ESP_ERR_INVALID_ARG, mpu6500_convert(NULL, &raw, &sample));
    TEST_ASSERT_EQUAL_HEX32(ESP_ERR_INVALID_ARG, mpu6500_convert(&s_sensor, NULL, &sample));
    TEST_ASSERT_EQUAL_HEX32(ESP_ERR_INVALID_ARG, mpu6500_convert(&s_sensor, &raw, NULL));
    TEST_ASSERT_EQUAL_UINT32(transfers, fake_i2c_transfer_count());
}

/* Verifies: SRS-MPU-006 */
static void test_calls_without_init_are_rejected(void)
{
    const mpu6500_gyro_calib_config_t calib_cfg = {
        .samples = 1U, .max_spread_centi_dps = 100, .max_offset_centi_dps = 2000};
    mpu6500_raw_t raw = {0};
    mpu6500_sample_t sample = {0};

    s_sensor = (mpu6500_t){0};
    TEST_ASSERT_EQUAL_HEX32(ESP_ERR_INVALID_STATE, mpu6500_read_raw(&s_sensor, &raw));
    TEST_ASSERT_EQUAL_HEX32(ESP_ERR_INVALID_STATE, mpu6500_calibrate_gyro(&s_sensor, &calib_cfg));
    TEST_ASSERT_EQUAL_HEX32(ESP_ERR_INVALID_STATE, mpu6500_convert(&s_sensor, &raw, &sample));
    TEST_ASSERT_EQUAL_UINT32(0U, fake_i2c_transfer_count());
}

/* mpu6500_read_raw() must fail with @p expected, use @p transfers transfers and leave the output unchanged. */
static void assert_read_raw_fails(esp_err_t expected, uint32_t transfers)
{
    const mpu6500_raw_t before = {
        .accel_x = 11, .accel_y = 22, .accel_z = 33, .gyro_x = 44, .gyro_y = 55, .gyro_z = 66};
    mpu6500_raw_t raw = before;
    const uint32_t count = fake_i2c_transfer_count();

    TEST_ASSERT_EQUAL_HEX32(expected, mpu6500_read_raw(&s_sensor, &raw));
    TEST_ASSERT_EQUAL_MEMORY(&before, &raw, sizeof(raw));
    TEST_ASSERT_EQUAL_UINT32(count + transfers, fake_i2c_transfer_count());
}

/* Two transfers in total, one of them the settings check, so all axes come from one burst. */
/* Verifies: SRS-MPU-008, SRS-MPU-009, SRS-MPU-010, SRS-MPU-015 */
static void test_read_raw_one_burst_and_convert(void)
{
    /* Accel 4096, -4096, 2048; temperature 0x7777 (not used); gyro 328, -656, 984. */
    static const uint8_t data[14] = {0x10, 0x00, 0xF0, 0x00, 0x08, 0x00, 0x77,
                                     0x77, 0x01, 0x48, 0xFD, 0x70, 0x03, 0xD8};
    mpu6500_raw_t raw = {0};
    mpu6500_sample_t sample = {0};

    init_ok();
    fake_i2c_set_regs(REG_DATA, data, sizeof(data));
    TEST_ASSERT_EQUAL_HEX32(ESP_OK, mpu6500_read_raw(&s_sensor, &raw));

    TEST_ASSERT_EQUAL_UINT32(INIT_TRANSFERS + READ_TRANSFERS, fake_i2c_transfer_count());
    TEST_ASSERT_EQUAL_INT16(4096, raw.accel_x);
    TEST_ASSERT_EQUAL_INT16(-4096, raw.accel_y);
    TEST_ASSERT_EQUAL_INT16(2048, raw.accel_z);
    TEST_ASSERT_EQUAL_INT16(328, raw.gyro_x);
    TEST_ASSERT_EQUAL_INT16(-656, raw.gyro_y);
    TEST_ASSERT_EQUAL_INT16(984, raw.gyro_z);

    /* 4096 counts/g and 32.8 counts/(deg/s), the ranges given to init; offset 0 before a calibration. */
    TEST_ASSERT_EQUAL_HEX32(ESP_OK, mpu6500_convert(&s_sensor, &raw, &sample));
    TEST_ASSERT_EQUAL_INT32(1000, sample.accel_x_mg);
    TEST_ASSERT_EQUAL_INT32(-1000, sample.accel_y_mg);
    TEST_ASSERT_EQUAL_INT32(500, sample.accel_z_mg);
    TEST_ASSERT_EQUAL_INT32(1000, sample.gyro_x_centi_dps);
    TEST_ASSERT_EQUAL_INT32(-2000, sample.gyro_y_centi_dps);
    TEST_ASSERT_EQUAL_INT32(3000, sample.gyro_z_centi_dps);
}

/* Verifies: SRS-MPU-011 */
static void test_read_raw_detects_lost_settings(void)
{
    static const uint8_t reset_values[SETTINGS_COUNT] = {0};
    static const uint8_t configured[SETTINGS_COUNT] = {0x09U, 0x03U, 0x10U, 0x10U, 0x03U};
    mpu6500_raw_t raw = {0};

    init_ok();
    fake_i2c_set_regs(REG_SETTINGS, reset_values, sizeof(reset_values));
    assert_read_raw_fails(ESP_ERR_INVALID_RESPONSE, READ_TRANSFERS);
    TEST_ASSERT_NOT_NULL(strstr(s_log, "read: settings lost"));

    /* Each register alone, at its reset value and with one wrong bit. */
    for (size_t i = 0U; i < SETTINGS_COUNT; i++) {
        fake_i2c_set_regs(REG_SETTINGS, configured, sizeof(configured));
        fake_i2c_set_reg((uint8_t)(REG_SETTINGS + i), (uint8_t)(configured[i] ^ 0x40U));
        assert_read_raw_fails(ESP_ERR_INVALID_RESPONSE, READ_TRANSFERS);

        fake_i2c_set_regs(REG_SETTINGS, configured, sizeof(configured));
        fake_i2c_set_reg((uint8_t)(REG_SETTINGS + i), 0x00U);
        assert_read_raw_fails(ESP_ERR_INVALID_RESPONSE, READ_TRANSFERS);
    }

    fake_i2c_set_regs(REG_SETTINGS, configured, sizeof(configured));
    TEST_ASSERT_EQUAL_HEX32(ESP_OK, mpu6500_read_raw(&s_sensor, &raw));
}

static void lose_power_after_first_read(uint32_t nth)
{
    if (nth == (INIT_TRANSFERS + 1U)) {
        fake_i2c_set_regs(REG_SETTINGS, (const uint8_t[SETTINGS_COUNT]){0}, SETTINGS_COUNT);
    }
}

/* The sensor resets between the two transfers: noticed only if the settings are read after the data. */
/* Verifies: SRS-MPU-011 */
static void test_read_raw_detects_power_loss_after_the_data(void)
{
    init_ok();
    fake_i2c_set_after_transfer(lose_power_after_first_read);
    assert_read_raw_fails(ESP_ERR_INVALID_RESPONSE, READ_TRANSFERS);
    TEST_ASSERT_EQUAL_HEX8(REG_DATA, fake_i2c_get_transfer(INIT_TRANSFERS).reg);
    TEST_ASSERT_EQUAL_HEX8(REG_SETTINGS, fake_i2c_get_transfer(INIT_TRANSFERS + 1U).reg);
}

/* At 2 g and 250 deg/s two settings registers are 0x00 on purpose. */
/* Verifies: SRS-MPU-011 */
static void test_read_raw_accepts_settings_that_are_zero(void)
{
    mpu6500_raw_t raw = {0};

    s_cfg.accel_range = MPU6500_ACCEL_RANGE_2G;
    s_cfg.gyro_range = MPU6500_GYRO_RANGE_250DPS;
    init_ok();
    TEST_ASSERT_EQUAL_HEX32(ESP_OK, mpu6500_read_raw(&s_sensor, &raw));
}

/* Verifies: SRS-MPU-011 */
static void test_read_raw_passes_on_bus_errors(void)
{
    init_ok();
    fake_i2c_fail_transfer(INIT_TRANSFERS + 1U, BUS_ERROR); /* Data read. */
    assert_read_raw_fails(BUS_ERROR, 1U);

    fake_i2c_fail_transfer(INIT_TRANSFERS + 3U, BUS_ERROR); /* Data read succeeds, settings read fails. */
    assert_read_raw_fails(BUS_ERROR, 2U);
    TEST_ASSERT_NULL(strstr(s_log, "settings lost")); /* The garbage of a failed read says nothing about settings. */
}

static void assert_offsets(int16_t x, int16_t y, int16_t z)
{
    TEST_ASSERT_EQUAL_INT16(x, s_sensor.gyro_offset.axis[0]);
    TEST_ASSERT_EQUAL_INT16(y, s_sensor.gyro_offset.axis[1]);
    TEST_ASSERT_EQUAL_INT16(z, s_sensor.gyro_offset.axis[2]);
}

/* One gyroscope sample as the six bytes 0x43..0x48. */
static void set_gyro(int16_t x, int16_t y, int16_t z)
{
    const uint16_t counts[3] = {(uint16_t)x, (uint16_t)y, (uint16_t)z};

    for (size_t i = 0U; i < 3U; i++) {
        fake_i2c_set_reg((uint8_t)(REG_GYRO_DATA + (2U * i)), (uint8_t)(counts[i] >> 8U));
        fake_i2c_set_reg((uint8_t)(REG_GYRO_DATA + (2U * i) + 1U), (uint8_t)(counts[i] & 0xFFU));
    }
}

static const mpu6500_gyro_calib_config_t s_calib_cfg = {
    .samples = 4U, .max_spread_centi_dps = 100, .max_offset_centi_dps = 2000};

/* Transfers before the calibration under test; the callbacks below derive the sample number from it. */
static uint32_t s_calib_start;

/* A new sample after each read: X -100, -98, -96, -94 (average -97), Y 270, 280, 290, 300 (285), Z -10. */
static void next_sample_at_rest(uint32_t nth)
{
    const int16_t done = (int16_t)((nth - s_calib_start) / READ_TRANSFERS);

    set_gyro((int16_t)(-100 + (2 * done)), (int16_t)(270 + (10 * done)), -10);
}

/* Only the last of the four samples differs: 34 counts, the limit is 33 (1 deg/s at 32.8 counts per deg/s). */
static void move_in_last_sample(uint32_t nth)
{
    set_gyro(0, 0, ((nth - s_calib_start) >= (3U * READ_TRANSFERS)) ? 34 : 0);
}

/* Verifies: SRS-MPU-013 */
static void test_calibration_waits_and_averages_every_sample(void)
{
    init_ok();
    assert_offsets(0, 0, 0);

    s_calib_start = fake_i2c_transfer_count();
    set_gyro(-100, 270, -10);
    fake_i2c_set_after_transfer(next_sample_at_rest);
    const TickType_t start = xTaskGetTickCount();
    TEST_ASSERT_EQUAL_HEX32(ESP_OK, mpu6500_calibrate_gyro(&s_sensor, &s_calib_cfg));
    TEST_ASSERT_EQUAL_UINT32(INIT_TRANSFERS + (4U * READ_TRANSFERS), fake_i2c_transfer_count());
    assert_offsets(-97, 285, -10);

    /* Gyroscope start-up 35 ms typical (PS 3.1). n ticks apart means more than n - 1 full ticks of 10 ms. */
    TickType_t previous = fake_i2c_get_transfer(s_calib_start).tick;
    TEST_ASSERT_GREATER_OR_EQUAL_UINT32(pdMS_TO_TICKS(40U) + 1U, previous - start);
    /* A new sample every 10 ms (100 Hz). */
    for (uint32_t i = 1U; i < 4U; i++) {
        const fake_i2c_transfer_t data = fake_i2c_get_transfer(s_calib_start + (i * READ_TRANSFERS));

        TEST_ASSERT_EQUAL_HEX8(REG_DATA, data.reg);
        TEST_ASSERT_GREATER_OR_EQUAL_UINT32(pdMS_TO_TICKS(10U), data.tick - previous);
        previous = data.tick;
    }
}

/* More than 255 samples: a count kept in 8 bits would show. */
/* Verifies: SRS-MPU-013 */
static void test_calibration_takes_more_than_255_samples(void)
{
    mpu6500_gyro_calib_config_t cfg = s_calib_cfg;

    cfg.samples = 260U;
    init_ok();
    set_gyro(-100, 270, -10);
    TEST_ASSERT_EQUAL_HEX32(ESP_OK, mpu6500_calibrate_gyro(&s_sensor, &cfg));
    TEST_ASSERT_EQUAL_UINT32(INIT_TRANSFERS + (260U * READ_TRANSFERS), fake_i2c_transfer_count());
    assert_offsets(-100, 270, -10);
}

/* Verifies: SRS-MPU-011, SRS-MPU-014 */
static void test_calibration_keeps_offsets_on_error(void)
{
    init_ok();
    set_gyro(-100, 270, -10);
    TEST_ASSERT_EQUAL_HEX32(ESP_OK, mpu6500_calibrate_gyro(&s_sensor, &s_calib_cfg));
    assert_offsets(-100, 270, -10);

    set_gyro(657, 0, 0); /* Offset too large: the limit is 656 counts. */
    TEST_ASSERT_EQUAL_HEX32(ESP_FAIL, mpu6500_calibrate_gyro(&s_sensor, &s_calib_cfg));
    assert_offsets(-100, 270, -10);

    s_calib_start = fake_i2c_transfer_count();
    set_gyro(0, 0, 0);
    fake_i2c_set_after_transfer(move_in_last_sample);
    TEST_ASSERT_EQUAL_HEX32(ESP_FAIL, mpu6500_calibrate_gyro(&s_sensor, &s_calib_cfg));
    assert_offsets(-100, 270, -10);
    fake_i2c_set_after_transfer(NULL);

    /* Bus error in the second sample: ends the calibration at once. */
    set_gyro(0, 0, 0);
    uint32_t before = fake_i2c_transfer_count();
    fake_i2c_fail_transfer(before + 3U, BUS_ERROR);
    TEST_ASSERT_EQUAL_HEX32(BUS_ERROR, mpu6500_calibrate_gyro(&s_sensor, &s_calib_cfg));
    TEST_ASSERT_EQUAL_UINT32(before + 3U, fake_i2c_transfer_count());
    assert_offsets(-100, 270, -10);

    /* Settings lost: the samples have the wrong scale. */
    before = fake_i2c_transfer_count();
    fake_i2c_set_reg(REG_GYRO_CONFIG, 0x00U);
    TEST_ASSERT_EQUAL_HEX32(ESP_ERR_INVALID_RESPONSE, mpu6500_calibrate_gyro(&s_sensor, &s_calib_cfg));
    TEST_ASSERT_EQUAL_UINT32(before + READ_TRANSFERS, fake_i2c_transfer_count());
    assert_offsets(-100, 270, -10);
}

void app_main(void)
{
    (void)esp_log_set_vprintf(capture_log);

    UNITY_BEGIN();
    RUN_TEST(test_init_attaches_with_the_callers_configuration);
    RUN_TEST(test_init_writes_all_registers_over_leftovers);
    RUN_TEST(test_init_logs_accel_offsets);
    RUN_TEST(test_init_writes_every_range);
    RUN_TEST(test_init_rejects_unknown_range_before_bus_use);
    RUN_TEST(test_init_rejects_other_ids);
    RUN_TEST(test_init_rejects_readback_mismatch_of_every_register);
    RUN_TEST(test_init_passes_on_error_of_every_transfer);
    RUN_TEST(test_init_add_device_failure);
    RUN_TEST(test_init_keeps_first_error_when_remove_fails);
    RUN_TEST(test_null_arguments_are_rejected);
    RUN_TEST(test_calls_without_init_are_rejected);
    RUN_TEST(test_read_raw_one_burst_and_convert);
    RUN_TEST(test_read_raw_detects_lost_settings);
    RUN_TEST(test_read_raw_detects_power_loss_after_the_data);
    RUN_TEST(test_read_raw_accepts_settings_that_are_zero);
    RUN_TEST(test_read_raw_passes_on_bus_errors);
    RUN_TEST(test_calibration_waits_and_averages_every_sample);
    RUN_TEST(test_calibration_takes_more_than_255_samples);
    RUN_TEST(test_calibration_keeps_offsets_on_error);
    (void)UNITY_END();
}
