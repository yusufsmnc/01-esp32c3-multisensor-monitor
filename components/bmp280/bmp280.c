/**
 * @file bmp280.c
 * @brief BMP280 driver: device attach and chip ID check (Step 5, task 1).
 */
#include "bmp280.h"

#include <stddef.h>

#include "esp_log.h"

/** Register addresses (datasheet section 4.3, table 18). */
#define BMP280_REG_ID (0xD0U)

/**
 * @brief Read @p len consecutive registers starting at @p reg.
 *
 * I2C read sequence (datasheet 5.2.2): START, addr+W, reg, repeated START, addr+R, data..., STOP.
 * i2c_master_transmit_receive() does exactly this in one call.
 * This function is the only place that talks to the bus; a host-test mock replaces only it later.
 */
static esp_err_t read_regs(const bmp280_t *sensor, uint8_t reg, uint8_t *data, size_t len)
{
    /* Local copy of the handle: passing sensor->dev directly (read through a const pointer) is reported by the
     * Cppcheck MISRA addon as Rule 11.8, although no qualifier of the pointed-to object is removed. */
    i2c_master_dev_handle_t dev = sensor->dev;

    /* Write phase: the register address. Read phase: len bytes, auto-increment from reg. */
    return i2c_master_transmit_receive(dev, &reg, 1U, data, len, (int)sensor->timeout_ms);
}

esp_err_t bmp280_init(bmp280_t *sensor, const bmp280_config_t *cfg)
{
    /* Block scope (MISRA Rule 8.9): only this function logs. Move to file scope when a second one does. */
    static const char *const TAG = "bmp280";
    esp_err_t err = ESP_OK;

    /* Header contract: on any error the sensor is left detached, also for a NULL cfg. */
    if (sensor != NULL) {
        sensor->dev = NULL;
        sensor->chip_id = 0U;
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
            err = read_regs(sensor, BMP280_REG_ID, &sensor->chip_id, 1U);

            if (err != ESP_OK) {
                // cppcheck-suppress [misra-c2012-10.1, misra-c2012-10.4] ; Deviation DEV-002: ESP-IDF log macro
                ESP_LOGE(TAG, "init: chip id read failed addr=0x%02x (err=%s/0x%x)", (unsigned)cfg->addr,
                         esp_err_to_name(err), (unsigned)err);
            } else if (sensor->chip_id == BMP280_CHIP_ID) {
                // cppcheck-suppress [misra-c2012-10.1, misra-c2012-10.4] ; Deviation DEV-002: ESP-IDF log macro
                ESP_LOGI(TAG, "init: chip_id=0x%02x addr=0x%02x", (unsigned)sensor->chip_id, (unsigned)cfg->addr);
            } else if (sensor->chip_id == BMP280_CHIP_ID_BME280) {
                err = ESP_ERR_NOT_SUPPORTED;
                // cppcheck-suppress [misra-c2012-10.1, misra-c2012-10.4] ; Deviation DEV-002: ESP-IDF log macro
                ESP_LOGE(TAG, "init: BME280 found, not supported yet chip_id=0x%02x addr=0x%02x (err=%s/0x%x)",
                         (unsigned)sensor->chip_id, (unsigned)cfg->addr, esp_err_to_name(err), (unsigned)err);
            } else {
                err = ESP_ERR_NOT_SUPPORTED;
                // cppcheck-suppress [misra-c2012-10.1, misra-c2012-10.4] ; Deviation DEV-002: ESP-IDF log macro
                ESP_LOGE(TAG, "init: unknown chip_id=0x%02x addr=0x%02x (err=%s/0x%x)", (unsigned)sensor->chip_id,
                         (unsigned)cfg->addr, esp_err_to_name(err), (unsigned)err);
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
