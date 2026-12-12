/**
 * @file mpu6500.c
 * @brief MPU-6500 driver: device attach, identity check (Step 6, task 1) and measurement settings (task 2).
 *
 * Implements: SRS-NFR-001, SRS-NFR-002 (whole file)
 */
#include "mpu6500.h"

#include <stdbool.h>
#include <stddef.h>

#include "esp_log.h"

static const char *const TAG = "mpu6500";

/** First settings register, SMPLRT_DIV (RM 4.4). The block is 0x19..0x1D. */
#define MPU6500_REG_SETTINGS_START (0x19U)
/** Position of each register in the settings block: address minus MPU6500_REG_SETTINGS_START. */
#define MPU6500_IDX_SMPLRT_DIV    (0U)
#define MPU6500_IDX_CONFIG        (1U)
#define MPU6500_IDX_GYRO_CONFIG   (2U)
#define MPU6500_IDX_ACCEL_CONFIG  (3U)
#define MPU6500_IDX_ACCEL_CONFIG2 (4U)
_Static_assert(MPU6500_SETTINGS_LEN == (MPU6500_IDX_ACCEL_CONFIG2 + 1U), "settings block length and indices differ");
/** Power management registers PWR_MGMT_1 and PWR_MGMT_2 (RM 4.34, 4.35). */
#define MPU6500_REG_PWR_MGMT_1 (0x6BU)
#define MPU6500_REG_PWR_MGMT_2 (0x6CU)
/** WHO_AM_I register: 8-bit device ID (RM 4.38). */
#define MPU6500_REG_WHO_AM_I (0x75U)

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
                err = configure(sensor);

                if (err != ESP_OK) {
                    // cppcheck-suppress [misra-c2012-10.1, misra-c2012-10.4] ; Deviation DEV-002: ESP-IDF log macro
                    ESP_LOGE(TAG, "init: configure failed addr=0x%02x (err=%s/0x%x)", (unsigned)cfg->addr,
                             esp_err_to_name(err), (unsigned)err);
                }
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
