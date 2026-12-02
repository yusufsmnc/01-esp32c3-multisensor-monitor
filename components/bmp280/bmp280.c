/**
 * @file bmp280.c
 * @brief BMP280 driver: device attach, chip ID check (Step 5, task 1) and calibration readout (task 2).
 */
#include "bmp280.h"

#include <stddef.h>

#include "esp_log.h"

/** Register addresses (datasheet section 4.3, table 18). */
#define BMP280_REG_ID (0xD0U)
/** First calibration register (dig_T1 LSB); 0x88..0x9F hold 12 x 16-bit values (datasheet 3.11.2). */
#define BMP280_REG_CALIB_START (0x88U)
/** Calibration block length in bytes: 3 temperature + 9 pressure values, 2 bytes each. */
#define BMP280_CALIB_LEN (24U)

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

/**
 * @brief Combine two bytes stored LSB first into an unsigned 16-bit value.
 * @param[in] buf Points at the LSB; buf[1] is the MSB. Caller guarantees 2 readable bytes.
 */
static uint16_t le_u16(const uint8_t *buf)
{
    /* Widen before shifting: an 8-bit value shifted by 8 would exceed its essential type (MISRA 12.2). */
    return (uint16_t)(((uint16_t)buf[1] << 8U) | (uint16_t)buf[0]);
}

/**
 * @brief Combine two bytes stored LSB first into a signed 16-bit value (two's complement on the wire).
 * @param[in] buf Points at the LSB; buf[1] is the MSB. Caller guarantees 2 readable bytes.
 */
static int16_t le_s16(const uint8_t *buf)
{
    const uint16_t u = le_u16(buf);
    int16_t s;

    /* uint16_t -> int16_t is implementation-defined above 0x7FFF (C11 6.3.1.3p3). Subtracting 2^16 in a wider
     * signed type gives the two's-complement value with fully defined conversions on every compiler. */
    if (u <= 0x7FFFU) {
        s = (int16_t)u;
    } else {
        s = (int16_t)((int32_t)u - ((int32_t)UINT16_MAX + 1));
    }

    return s;
}

/**
 * @brief Read the 24-byte calibration block in one burst and decode it into sensor->calib.
 * @return ESP_OK, the I2C error from read_regs(), or ESP_ERR_INVALID_RESPONSE if dig_T1 or dig_P1 is 0.
 *         sensor->calib is written only on ESP_OK.
 */
static esp_err_t read_calib(bmp280_t *sensor)
{
    uint8_t raw[BMP280_CALIB_LEN] = {0}; /* Exactly {0}: the MISRA Rule 9.3 exception does not accept {0U}. */
    esp_err_t err = read_regs(sensor, BMP280_REG_CALIB_START, raw, sizeof(raw));

    if (err == ESP_OK) {
        /* Field-by-field instead of an initializer list: keeps function calls out of the initializer (MISRA 13.1). */
        bmp280_calib_t calib = {0};

        calib.dig_t1 = le_u16(&raw[0]);
        calib.dig_t2 = le_s16(&raw[2]);
        calib.dig_t3 = le_s16(&raw[4]);
        calib.dig_p1 = le_u16(&raw[6]);
        calib.dig_p2 = le_s16(&raw[8]);
        calib.dig_p3 = le_s16(&raw[10]);
        calib.dig_p4 = le_s16(&raw[12]);
        calib.dig_p5 = le_s16(&raw[14]);
        calib.dig_p6 = le_s16(&raw[16]);
        calib.dig_p7 = le_s16(&raw[18]);
        calib.dig_p8 = le_s16(&raw[20]);
        calib.dig_p9 = le_s16(&raw[22]);

        /* A zero here means the bus returned garbage; dig_P1 is also a divisor in the pressure formula. */
        if ((calib.dig_t1 == 0U) || (calib.dig_p1 == 0U)) {
            err = ESP_ERR_INVALID_RESPONSE;
        } else {
            sensor->calib = calib;
        }
    }

    return err;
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
        sensor->calib = (bmp280_calib_t){0};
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
                err = read_calib(sensor);

                if (err != ESP_OK) {
                    // cppcheck-suppress [misra-c2012-10.1, misra-c2012-10.4] ; Deviation DEV-002: ESP-IDF log macro
                    ESP_LOGE(TAG, "init: calibration read failed addr=0x%02x (err=%s/0x%x)", (unsigned)cfg->addr,
                             esp_err_to_name(err), (unsigned)err);
                } else {
                    const bmp280_calib_t *c = &sensor->calib;
                    /* One-off evidence for board verification; values are per-part factory trimming. */
                    // cppcheck-suppress [misra-c2012-10.1, misra-c2012-10.4] ; Deviation DEV-002: ESP-IDF log macro
                    ESP_LOGI(TAG, "init: calib t1=%u t2=%d t3=%d", (unsigned)c->dig_t1, (int)c->dig_t2, (int)c->dig_t3);
                    // cppcheck-suppress [misra-c2012-10.1, misra-c2012-10.4] ; Deviation DEV-002: ESP-IDF log macro
                    ESP_LOGI(TAG, "init: calib p1=%u p2=%d p3=%d p4=%d p5=%d p6=%d p7=%d p8=%d p9=%d",
                             (unsigned)c->dig_p1, (int)c->dig_p2, (int)c->dig_p3, (int)c->dig_p4, (int)c->dig_p5,
                             (int)c->dig_p6, (int)c->dig_p7, (int)c->dig_p8, (int)c->dig_p9);
                }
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
