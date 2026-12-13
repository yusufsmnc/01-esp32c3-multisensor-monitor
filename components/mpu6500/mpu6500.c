/**
 * @file mpu6500.c
 * @brief MPU-6500 driver (Step 6): attach, identity check, settings, clearing of leftover registers, raw data.
 *
 * Implements: SRS-NFR-001, SRS-NFR-002 (whole file)
 */
#include "mpu6500.h"

#include <stdbool.h>
#include <stddef.h>

#include "esp_log.h"

static const char *const TAG = "mpu6500";

/** First gyroscope offset register, XG_OFFSET_H (RM 4.3). The block is 0x13..0x18: X, Y, Z, high byte first. */
#define MPU6500_REG_GYRO_OFFSET_START (0x13U)
#define MPU6500_GYRO_OFFSET_LEN       (6U)
/** Position of the high byte of each axis in the gyroscope offset block. */
#define MPU6500_IDX_GYRO_OFFSET_X (0U)
#define MPU6500_IDX_GYRO_OFFSET_Y (2U)
#define MPU6500_IDX_GYRO_OFFSET_Z (4U)
/** First settings register, SMPLRT_DIV (RM 4.4). The block is 0x19..0x1D. */
#define MPU6500_REG_SETTINGS_START (0x19U)
/** Position of each register in the settings block: address minus MPU6500_REG_SETTINGS_START. */
#define MPU6500_IDX_SMPLRT_DIV    (0U)
#define MPU6500_IDX_CONFIG        (1U)
#define MPU6500_IDX_GYRO_CONFIG   (2U)
#define MPU6500_IDX_ACCEL_CONFIG  (3U)
#define MPU6500_IDX_ACCEL_CONFIG2 (4U)
_Static_assert(MPU6500_SETTINGS_LEN == (MPU6500_IDX_ACCEL_CONFIG2 + 1U), "settings block length and indices differ");
/** First data register, ACCEL_XOUT_H (RM 4.22..4.24). The block is 0x3B..0x48, every value high byte first. */
#define MPU6500_REG_DATA_START (0x3BU)
#define MPU6500_DATA_LEN       (14U)
/** Position of the high byte of each value in the data block. Bytes 6 and 7 are the temperature, not used. */
#define MPU6500_IDX_ACCEL_X (0U)
#define MPU6500_IDX_ACCEL_Y (2U)
#define MPU6500_IDX_ACCEL_Z (4U)
#define MPU6500_IDX_GYRO_X  (8U)
#define MPU6500_IDX_GYRO_Y  (10U)
#define MPU6500_IDX_GYRO_Z  (12U)
/** FIFO_EN: selects the data written to the FIFO (RM 4.11). */
#define MPU6500_REG_FIFO_EN (0x23U)
/** USER_CTRL: enables DMP, FIFO and the sensor's own I2C master (RM 4.33). */
#define MPU6500_REG_USER_CTRL (0x6AU)
/** Power management registers PWR_MGMT_1 and PWR_MGMT_2 (RM 4.34, 4.35). */
#define MPU6500_REG_PWR_MGMT_1 (0x6BU)
#define MPU6500_REG_PWR_MGMT_2 (0x6CU)
/** WHO_AM_I register: 8-bit device ID (RM 4.38). */
#define MPU6500_REG_WHO_AM_I (0x75U)
/** First accelerometer offset register, XA_OFFS_H (RM 4.39, MPU-6500 mode). 0x79 and 0x7C are not documented. */
#define MPU6500_REG_ACCEL_OFFSET_START (0x77U)
#define MPU6500_ACCEL_OFFSET_LEN       (8U)
/** Position of the high byte of each axis in the accelerometer offset block. */
#define MPU6500_IDX_ACCEL_OFFSET_X (0U)
#define MPU6500_IDX_ACCEL_OFFSET_Y (3U)
#define MPU6500_IDX_ACCEL_OFFSET_Z (6U)

/** PWR_MGMT_1: no reset, no sleep, CLKSEL = 1 (best available clock source, RM 4.34). */
#define MPU6500_PWR_MGMT_1_VALUE (0x01U)
/** PWR_MGMT_2: all accelerometer and gyroscope axes on (RM 4.35). */
#define MPU6500_PWR_MGMT_2_VALUE (0x00U)
/** SMPLRT_DIV: 1 kHz / (1 + 9) = 100 Hz (RM 4.4). */
#define MPU6500_SMPLRT_DIV_100HZ (0x09U)
/** CONFIG: DLPF_CFG = 3, gyroscope bandwidth 41 Hz at 1 kHz (RM 4.5). FIFO and FSYNC functions off. */
#define MPU6500_CONFIG_DLPF_41HZ (0x03U)
/** ACCEL_CONFIG2: A_DLPF_CFG = 3, accelerometer bandwidth 41 Hz at 1 kHz, filter not bypassed (RM 4.8). */
#define MPU6500_ACCEL_CONFIG2_DLPF_41HZ (0x03U)

/** Every gyroscope offset byte: no offset added by the sensor (RM 4.3). */
#define MPU6500_GYRO_OFFSET_NONE (0x00U)
/** FIFO_EN: nothing is written to the FIFO (RM 4.11). */
#define MPU6500_FIFO_EN_NONE (0x00U)
/** USER_CTRL: DMP, FIFO and I2C master off, no reset bit set (RM 4.33). */
#define MPU6500_USER_CTRL_OFF (0x00U)

/** Full-scale codes in bits 4:3 of GYRO_CONFIG and ACCEL_CONFIG (RM 4.6, 4.7); self-test and FCHOICE_B bits are 0. */
#define MPU6500_FS_SEL_0 (0x00U)
#define MPU6500_FS_SEL_1 (0x08U)
#define MPU6500_FS_SEL_2 (0x10U)
#define MPU6500_FS_SEL_3 (0x18U)

/**
 * @brief Read @p len consecutive registers starting at @p reg.
 *
 * I2C read sequence (PS 6.3): START, addr+W, reg, repeated START, addr+R, data..., STOP.
 * i2c_master_transmit_receive() does exactly this in one call.
 * This function is the only place that reads from the bus; a host-test mock replaces only it and write_reg() later.
 *
 * Implements: SRS-MPU-007
 */
static esp_err_t read_regs(const mpu6500_t *sensor, uint8_t reg, uint8_t *data, size_t len)
{
    /* Local copy of the handle: passing sensor->dev directly (read through a const pointer) is reported by the
     * Cppcheck MISRA addon as Rule 11.8, although no qualifier of the pointed-to object is removed. */
    i2c_master_dev_handle_t dev = sensor->dev;

    return i2c_master_transmit_receive(dev, &reg, 1U, data, len, (int)sensor->timeout_ms);
}

/**
 * @brief Write one register. I2C write sequence (PS 6.3): START, addr+W, reg, value, STOP.
 *
 * Implements: SRS-MPU-007
 */
static esp_err_t write_reg(const mpu6500_t *sensor, uint8_t reg, uint8_t value)
{
    const uint8_t buf[2] = {reg, value};
    /* Local copy of the handle: see read_regs() (Cppcheck Rule 11.8 report). */
    i2c_master_dev_handle_t dev = sensor->dev;

    return i2c_master_transmit(dev, buf, sizeof(buf), (int)sensor->timeout_ms);
}

/**
 * @brief Fill the settings block for registers 0x19..0x1D from the configured ranges.
 * @param[out] sensor Only sensor->settings is written; valid when the function returns true.
 * @return false if a range is not one of the enum values.
 *
 * Implements: SRS-MPU-003
 */
static bool build_settings(const mpu6500_config_t *cfg, mpu6500_t *sensor)
{
    bool valid = true;

    sensor->settings[MPU6500_IDX_SMPLRT_DIV] = MPU6500_SMPLRT_DIV_100HZ;
    sensor->settings[MPU6500_IDX_CONFIG] = MPU6500_CONFIG_DLPF_41HZ;
    sensor->settings[MPU6500_IDX_ACCEL_CONFIG2] = MPU6500_ACCEL_CONFIG2_DLPF_41HZ;

    switch (cfg->gyro_range) {
        case MPU6500_GYRO_RANGE_250DPS:
            sensor->settings[MPU6500_IDX_GYRO_CONFIG] = MPU6500_FS_SEL_0;
            break;
        case MPU6500_GYRO_RANGE_500DPS:
            sensor->settings[MPU6500_IDX_GYRO_CONFIG] = MPU6500_FS_SEL_1;
            break;
        case MPU6500_GYRO_RANGE_1000DPS:
            sensor->settings[MPU6500_IDX_GYRO_CONFIG] = MPU6500_FS_SEL_2;
            break;
        case MPU6500_GYRO_RANGE_2000DPS:
            sensor->settings[MPU6500_IDX_GYRO_CONFIG] = MPU6500_FS_SEL_3;
            break;
        default:
            valid = false;
            break;
    }

    switch (cfg->accel_range) {
        case MPU6500_ACCEL_RANGE_2G:
            sensor->settings[MPU6500_IDX_ACCEL_CONFIG] = MPU6500_FS_SEL_0;
            break;
        case MPU6500_ACCEL_RANGE_4G:
            sensor->settings[MPU6500_IDX_ACCEL_CONFIG] = MPU6500_FS_SEL_1;
            break;
        case MPU6500_ACCEL_RANGE_8G:
            sensor->settings[MPU6500_IDX_ACCEL_CONFIG] = MPU6500_FS_SEL_2;
            break;
        case MPU6500_ACCEL_RANGE_16G:
            sensor->settings[MPU6500_IDX_ACCEL_CONFIG] = MPU6500_FS_SEL_3;
            break;
        default:
            valid = false;
            break;
    }

    return valid;
}

/**
 * @brief Read WHO_AM_I and accept only an MPU-6500. Logs the result.
 * @return ESP_OK, ESP_ERR_NOT_SUPPORTED for another ID, or the I2C error.
 *
 * Implements: SRS-MPU-001
 */
static esp_err_t check_identity(mpu6500_t *sensor, uint16_t addr)
{
    esp_err_t err = read_regs(sensor, MPU6500_REG_WHO_AM_I, &sensor->who_am_i, 1U);

    if (err != ESP_OK) {
        // cppcheck-suppress [misra-c2012-10.1, misra-c2012-10.4] ; Deviation DEV-002: ESP-IDF log macro
        ESP_LOGE(TAG, "init: who_am_i read failed addr=0x%02x (err=%s/0x%x)", (unsigned)addr, esp_err_to_name(err),
                 (unsigned)err);
    } else if (sensor->who_am_i == MPU6500_WHO_AM_I_VALUE) {
        // cppcheck-suppress [misra-c2012-10.1, misra-c2012-10.4] ; Deviation DEV-002: ESP-IDF log macro
        ESP_LOGI(TAG, "init: who_am_i=0x%02x addr=0x%02x", (unsigned)sensor->who_am_i, (unsigned)addr);
    } else {
        err = ESP_ERR_NOT_SUPPORTED;
        // cppcheck-suppress [misra-c2012-10.1, misra-c2012-10.4] ; Deviation DEV-002: ESP-IDF log macro
        ESP_LOGE(TAG, "init: unknown who_am_i=0x%02x expected=0x%02x addr=0x%02x (err=%s/0x%x)",
                 (unsigned)sensor->who_am_i, (unsigned)MPU6500_WHO_AM_I_VALUE, (unsigned)addr, esp_err_to_name(err),
                 (unsigned)err);
    }

    return err;
}

/**
 * @brief Write power management and settings registers, then read all of them back and compare.
 *
 * An ACK only proves that a device took the bytes, not that the register holds the value. Power management comes
 * first, so the sensor is awake when the settings are written.
 *
 * @return ESP_OK, the I2C error of the first failing transfer, or ESP_ERR_INVALID_RESPONSE on a mismatch.
 *
 * Implements: SRS-MPU-002, SRS-MPU-003, SRS-MPU-004
 */
static esp_err_t configure(const mpu6500_t *sensor)
{
    uint8_t pwr[2] = {0};                         /* Read-back of PWR_MGMT_1, PWR_MGMT_2. */
    uint8_t readback[MPU6500_SETTINGS_LEN] = {0}; /* Read-back of 0x19..0x1D. */
    esp_err_t err = write_reg(sensor, MPU6500_REG_PWR_MGMT_1, MPU6500_PWR_MGMT_1_VALUE);

    if (err == ESP_OK) {
        err = write_reg(sensor, MPU6500_REG_PWR_MGMT_2, MPU6500_PWR_MGMT_2_VALUE);
    }

    uint8_t written = 0U;
    while ((written < MPU6500_SETTINGS_LEN) && (err == ESP_OK)) {
        err = write_reg(sensor, (uint8_t)(MPU6500_REG_SETTINGS_START + written), sensor->settings[written]);
        written++;
    }

    if (err == ESP_OK) {
        err = read_regs(sensor, MPU6500_REG_PWR_MGMT_1, pwr, sizeof(pwr));
    }
    if (err == ESP_OK) {
        err = read_regs(sensor, MPU6500_REG_SETTINGS_START, readback, sizeof(readback));
    }

    if (err == ESP_OK) {
        bool match = (pwr[0] == MPU6500_PWR_MGMT_1_VALUE) && (pwr[1] == MPU6500_PWR_MGMT_2_VALUE);

        for (uint8_t i = 0U; i < MPU6500_SETTINGS_LEN; i++) {
            if (readback[i] != sensor->settings[i]) {
                match = false;
            }
        }
        if (!match) {
            err = ESP_ERR_INVALID_RESPONSE;
        }

        /* The values read from the sensor, not the ones written: on a mismatch they show which register differs. */
        // cppcheck-suppress [misra-c2012-10.1, misra-c2012-10.4] ; Deviation DEV-002: ESP-IDF log macro
        ESP_LOGI(
            TAG,
            "init: readback pwr_mgmt_1=0x%02x pwr_mgmt_2=0x%02x smplrt_div=0x%02x config=0x%02x gyro_config=0x%02x "
            "accel_config=0x%02x accel_config2=0x%02x match=%d",
            (unsigned)pwr[0], (unsigned)pwr[1], (unsigned)readback[MPU6500_IDX_SMPLRT_DIV],
            (unsigned)readback[MPU6500_IDX_CONFIG], (unsigned)readback[MPU6500_IDX_GYRO_CONFIG],
            (unsigned)readback[MPU6500_IDX_ACCEL_CONFIG], (unsigned)readback[MPU6500_IDX_ACCEL_CONFIG2], match ? 1 : 0);
    }

    return err;
}

/**
 * @brief Combine two register bytes, high byte first, into one 16-bit value.
 *
 * Implements: SRS-MPU-009, SRS-MPU-016, SRS-MPU-017 (helper)
 */
static uint16_t be16(uint8_t high, uint8_t low)
{
    const uint32_t value = ((uint32_t)high << 8U) | (uint32_t)low;

    return (uint16_t)value;
}

/**
 * @brief Decode a 16-bit two's complement value, high byte first, without an implementation-defined cast.
 *
 * Implements: SRS-MPU-009
 */
static int16_t be16_signed(uint8_t high, uint8_t low)
{
    int32_t value = (int32_t)be16(high, low);

    if (value > INT16_MAX) {
        value -= 65536; /* 2^16: 0x8000..0xFFFF are the values -32768..-1. */
    }

    return (int16_t)value;
}

/**
 * @brief Clear gyroscope offsets, FIFO_EN and USER_CTRL, then read them back and compare.
 *
 * An ESP32 reset does not reset the sensor, so an earlier firmware can have left values here. An old gyroscope offset
 * would shift every sample without any error. USER_CTRL comes first, to request the DMP stop as early as possible; the
 * DMP stops only after its current processing round (RM 4.33).
 *
 * @return ESP_OK, the I2C error of the first failing transfer, or ESP_ERR_INVALID_RESPONSE on a mismatch.
 *
 * Implements: SRS-MPU-016
 */
static esp_err_t clear_leftovers(const mpu6500_t *sensor)
{
    uint8_t user_ctrl = 0U;
    uint8_t fifo_en = 0U;
    uint8_t offset[MPU6500_GYRO_OFFSET_LEN] = {0};
    esp_err_t err = write_reg(sensor, MPU6500_REG_USER_CTRL, MPU6500_USER_CTRL_OFF);

    if (err == ESP_OK) {
        err = write_reg(sensor, MPU6500_REG_FIFO_EN, MPU6500_FIFO_EN_NONE);
    }

    uint8_t written = 0U;
    while ((written < MPU6500_GYRO_OFFSET_LEN) && (err == ESP_OK)) {
        err = write_reg(sensor, (uint8_t)(MPU6500_REG_GYRO_OFFSET_START + written), MPU6500_GYRO_OFFSET_NONE);
        written++;
    }

    if (err == ESP_OK) {
        err = read_regs(sensor, MPU6500_REG_USER_CTRL, &user_ctrl, 1U);
    }
    if (err == ESP_OK) {
        err = read_regs(sensor, MPU6500_REG_FIFO_EN, &fifo_en, 1U);
    }
    if (err == ESP_OK) {
        err = read_regs(sensor, MPU6500_REG_GYRO_OFFSET_START, offset, sizeof(offset));
    }

    if (err == ESP_OK) {
        bool match = (user_ctrl == MPU6500_USER_CTRL_OFF) && (fifo_en == MPU6500_FIFO_EN_NONE);

        for (uint8_t i = 0U; i < MPU6500_GYRO_OFFSET_LEN; i++) {
            if (offset[i] != MPU6500_GYRO_OFFSET_NONE) {
                match = false;
            }
        }
        if (!match) {
            err = ESP_ERR_INVALID_RESPONSE;
        }

        const uint16_t x = be16(offset[MPU6500_IDX_GYRO_OFFSET_X], offset[MPU6500_IDX_GYRO_OFFSET_X + 1U]);
        const uint16_t y = be16(offset[MPU6500_IDX_GYRO_OFFSET_Y], offset[MPU6500_IDX_GYRO_OFFSET_Y + 1U]);
        const uint16_t z = be16(offset[MPU6500_IDX_GYRO_OFFSET_Z], offset[MPU6500_IDX_GYRO_OFFSET_Z + 1U]);

        // cppcheck-suppress [misra-c2012-10.1, misra-c2012-10.4] ; Deviation DEV-002: ESP-IDF log macro
        ESP_LOGI(TAG,
                 "init: cleared user_ctrl=0x%02x fifo_en=0x%02x gyro_offset_x=0x%04x gyro_offset_y=0x%04x "
                 "gyro_offset_z=0x%04x match=%d",
                 (unsigned)user_ctrl, (unsigned)fifo_en, (unsigned)x, (unsigned)y, (unsigned)z, match ? 1 : 0);
    }

    return err;
}

/**
 * @brief Read and log the accelerometer offset registers. They are never written.
 *
 * RM 4.39 gives 0x00 as reset value, but the project's module reads other values, also after a power cycle: probably
 * factory values (ADR-021). A failed read aborts init like any other I2C error. The raw register pairs are logged: the
 * offset is in bits 15:1, bit 0 is reserved.
 *
 * Implements: SRS-MPU-017
 */
static esp_err_t log_accel_offsets(const mpu6500_t *sensor)
{
    uint8_t raw[MPU6500_ACCEL_OFFSET_LEN] = {0};
    const esp_err_t err = read_regs(sensor, MPU6500_REG_ACCEL_OFFSET_START, raw, sizeof(raw));

    if (err == ESP_OK) {
        const uint16_t x = be16(raw[MPU6500_IDX_ACCEL_OFFSET_X], raw[MPU6500_IDX_ACCEL_OFFSET_X + 1U]);
        const uint16_t y = be16(raw[MPU6500_IDX_ACCEL_OFFSET_Y], raw[MPU6500_IDX_ACCEL_OFFSET_Y + 1U]);
        const uint16_t z = be16(raw[MPU6500_IDX_ACCEL_OFFSET_Z], raw[MPU6500_IDX_ACCEL_OFFSET_Z + 1U]);

        // cppcheck-suppress [misra-c2012-10.1, misra-c2012-10.4] ; Deviation DEV-002: ESP-IDF log macro
        ESP_LOGI(TAG, "init: accel offset registers x=0x%04x y=0x%04x z=0x%04x", (unsigned)x, (unsigned)y, (unsigned)z);
    }

    return err;
}

/**
 * @brief Run all register steps after the identity check. Logs which step failed.
 * @return ESP_OK or the error of the first failing step.
 *
 * Implements: SRS-MPU-005 (error reporting)
 */
static esp_err_t setup_registers(const mpu6500_t *sensor, uint16_t addr)
{
    const char *step = "configure";
    esp_err_t err = configure(sensor);

    if (err == ESP_OK) {
        step = "clear leftovers";
        err = clear_leftovers(sensor);
    }
    if (err == ESP_OK) {
        step = "accel offset read";
        err = log_accel_offsets(sensor);
    }
    if (err != ESP_OK) {
        // cppcheck-suppress [misra-c2012-10.1, misra-c2012-10.4] ; Deviation DEV-002: ESP-IDF log macro
        ESP_LOGE(TAG, "init: %s failed addr=0x%02x (err=%s/0x%x)", step, (unsigned)addr, esp_err_to_name(err),
                 (unsigned)err);
    }

    return err;
}

/* Implements: SRS-MPU-005, SRS-MPU-006 */
esp_err_t mpu6500_init(mpu6500_t *sensor, const mpu6500_config_t *cfg)
{
    esp_err_t err = ESP_OK;

    /* Header contract: on any error the sensor is left detached, also for a NULL cfg. */
    if (sensor != NULL) {
        sensor->dev = NULL;
        sensor->who_am_i = 0U;
    }

    /* || short-circuits: cfg is only read when it is not NULL. */
    if ((sensor == NULL) || (cfg == NULL) || (cfg->bus == NULL)) {
        err = ESP_ERR_INVALID_ARG;
    } else if (!build_settings(cfg, sensor)) {
        err = ESP_ERR_INVALID_ARG; /* Unknown range: rejected before the bus is used. */
    } else {
        sensor->timeout_ms = cfg->timeout_ms;

        const i2c_device_config_t dev_cfg = {
            .dev_addr_length = I2C_ADDR_BIT_LEN_7,
            .device_address = cfg->addr,
            .scl_speed_hz = cfg->scl_speed_hz,
        };

        /* Deviation DEV-003: i2c_master_bus_add_device() allocates the device object on the heap.
         * Called once at boot; the device is removed only on an init error below. */
        i2c_master_bus_handle_t bus = cfg->bus; /* Local copy: see read_regs() (Cppcheck Rule 11.8 report). */
        err = i2c_master_bus_add_device(bus, &dev_cfg, &sensor->dev);

        if (err != ESP_OK) {
            // cppcheck-suppress [misra-c2012-10.1, misra-c2012-10.4] ; Deviation DEV-002: ESP-IDF log macro
            ESP_LOGE(TAG, "init: add device failed addr=0x%02x (err=%s/0x%x)", (unsigned)cfg->addr,
                     esp_err_to_name(err), (unsigned)err);
        } else {
            err = check_identity(sensor, cfg->addr);

            if (err == ESP_OK) {
                err = setup_registers(sensor, cfg->addr);
            }
        }

        /* Never leave a half-initialised handle behind. */
        if ((err != ESP_OK) && (sensor->dev != NULL)) {
            const esp_err_t rm_err = i2c_master_bus_rm_device(sensor->dev);

            if (rm_err != ESP_OK) {
                // cppcheck-suppress [misra-c2012-10.1, misra-c2012-10.4] ; Deviation DEV-002: ESP-IDF log macro
                ESP_LOGW(TAG, "init: remove device failed (err=%s/0x%x)", esp_err_to_name(rm_err), (unsigned)rm_err);
            }
            sensor->dev = NULL;
        }
    }

    return err;
}

/* Implements: SRS-MPU-006, SRS-MPU-008 */
esp_err_t mpu6500_read_raw(const mpu6500_t *sensor, mpu6500_raw_t *raw)
{
    esp_err_t err = ESP_OK;

    if ((sensor == NULL) || (raw == NULL)) {
        err = ESP_ERR_INVALID_ARG;
    } else if (sensor->dev == NULL) {
        err = ESP_ERR_INVALID_STATE;
    } else {
        uint8_t data[MPU6500_DATA_LEN] = {0};

        err = read_regs(sensor, MPU6500_REG_DATA_START, data, sizeof(data));
        if (err == ESP_OK) {
            raw->accel_x = be16_signed(data[MPU6500_IDX_ACCEL_X], data[MPU6500_IDX_ACCEL_X + 1U]);
            raw->accel_y = be16_signed(data[MPU6500_IDX_ACCEL_Y], data[MPU6500_IDX_ACCEL_Y + 1U]);
            raw->accel_z = be16_signed(data[MPU6500_IDX_ACCEL_Z], data[MPU6500_IDX_ACCEL_Z + 1U]);
            raw->gyro_x = be16_signed(data[MPU6500_IDX_GYRO_X], data[MPU6500_IDX_GYRO_X + 1U]);
            raw->gyro_y = be16_signed(data[MPU6500_IDX_GYRO_Y], data[MPU6500_IDX_GYRO_Y + 1U]);
            raw->gyro_z = be16_signed(data[MPU6500_IDX_GYRO_Z], data[MPU6500_IDX_GYRO_Z + 1U]);
        }
    }

    return err;
}
