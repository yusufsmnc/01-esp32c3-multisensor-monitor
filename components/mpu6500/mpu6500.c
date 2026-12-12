/**
 * @file mpu6500.c
 * @brief MPU-6500 driver: device attach and identity check (Step 6, task 1).
 *
 * Implements: SRS-NFR-001, SRS-NFR-002 (whole file)
 */
#include "mpu6500.h"

#include <stddef.h>

#include "esp_log.h"

/** WHO_AM_I register: 8-bit device ID (RM 4.38). */
#define MPU6500_REG_WHO_AM_I (0x75U)

/**
 * @brief Read @p len consecutive registers starting at @p reg.
 *
 * I2C read sequence (PS 6.3): START, addr+W, reg, repeated START, addr+R, data..., STOP.
 * i2c_master_transmit_receive() does exactly this in one call.
 * This function is the only place that reads from the bus; a host-test mock replaces only it later.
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

/* Implements: SRS-MPU-001, SRS-MPU-005, SRS-MPU-006 */
esp_err_t mpu6500_init(mpu6500_t *sensor, const mpu6500_config_t *cfg)
{
    static const char *const TAG = "mpu6500"; /* Block scope: only this function logs (MISRA Rule 8.9). */
    esp_err_t err = ESP_OK;

    /* Header contract: on any error the sensor is left detached, also for a NULL cfg. */
    if (sensor != NULL) {
        sensor->dev = NULL;
        sensor->who_am_i = 0U;
    }

    /* || short-circuits: cfg->bus is only read when cfg is not NULL. */
    if ((sensor == NULL) || (cfg == NULL) || (cfg->bus == NULL)) {
        err = ESP_ERR_INVALID_ARG;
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
            err = read_regs(sensor, MPU6500_REG_WHO_AM_I, &sensor->who_am_i, 1U);

            if (err != ESP_OK) {
                // cppcheck-suppress [misra-c2012-10.1, misra-c2012-10.4] ; Deviation DEV-002: ESP-IDF log macro
                ESP_LOGE(TAG, "init: who_am_i read failed addr=0x%02x (err=%s/0x%x)", (unsigned)cfg->addr,
                         esp_err_to_name(err), (unsigned)err);
            } else if (sensor->who_am_i == MPU6500_WHO_AM_I_VALUE) {
                // cppcheck-suppress [misra-c2012-10.1, misra-c2012-10.4] ; Deviation DEV-002: ESP-IDF log macro
                ESP_LOGI(TAG, "init: who_am_i=0x%02x addr=0x%02x", (unsigned)sensor->who_am_i, (unsigned)cfg->addr);
            } else {
                err = ESP_ERR_NOT_SUPPORTED;
                // cppcheck-suppress [misra-c2012-10.1, misra-c2012-10.4] ; Deviation DEV-002: ESP-IDF log macro
                ESP_LOGE(TAG, "init: unknown who_am_i=0x%02x expected=0x%02x addr=0x%02x (err=%s/0x%x)",
                         (unsigned)sensor->who_am_i, (unsigned)MPU6500_WHO_AM_I_VALUE, (unsigned)cfg->addr,
                         esp_err_to_name(err), (unsigned)err);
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
