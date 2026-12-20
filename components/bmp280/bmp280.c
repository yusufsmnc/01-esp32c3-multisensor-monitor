/**
 * @file bmp280.c
 * @brief BMP280 driver: device attach, chip ID check (Step 5, task 1), calibration readout (task 2),
 *        measurement settings (task 3a), forced-mode raw readout (task 3b) and the compensation wrapper (task 3c).
 *
 * Implements: SRS-NFR-001, SRS-NFR-002 (whole file)
 */
#include "bmp280.h"

#include <stddef.h>

#include "esp_log.h"

/* File scope since task 3b: bmp280_init() and configure() both log (MISRA Rule 8.9 allows it once two functions
 * use it). */
static const char *const TAG = "bmp280";

/** Register addresses (datasheet section 4.3, table 18). */
#define BMP280_REG_ID (0xD0U)
/** First calibration register (dig_T1 LSB); 0x88..0x9F hold 12 x 16-bit values (datasheet 3.11.2). */
#define BMP280_REG_CALIB_START (0x88U)
/** Calibration block length in bytes: 3 temperature + 9 pressure values, 2 bytes each. */
#define BMP280_CALIB_LEN (24U)

/** "ctrl_meas" register: osrs_t[7:5], osrs_p[4:2], mode[1:0] (datasheet 4.3.4, table 20). */
#define BMP280_REG_CTRL_MEAS (0xF4U)
/** "config" register: t_sb[7:5], filter[4:2], spi3w_en[0] (datasheet 4.3.5, table 23). */
#define BMP280_REG_CONFIG (0xF5U)

/** Bit position of osrs_t in ctrl_meas (table 20). */
#define BMP280_OSRS_T_SHIFT (5U)
/** Bit position of osrs_p in ctrl_meas (table 20). */
#define BMP280_OSRS_P_SHIFT (2U)
/** Oversampling x1 code, same for osrs_t and osrs_p (tables 21 and 22). */
#define BMP280_OSRS_X1 (0x01U)
/** mode[1:0] = 00: sleep, no conversion running (datasheet 3.6, table 10). */
#define BMP280_MODE_SLEEP (0x00U)
/** mode[1:0] field of ctrl_meas (table 20). */
#define BMP280_MODE_MASK (0x03U)
/** osrs_t[7:5] and osrs_p[4:2] fields of ctrl_meas together (table 20). */
#define BMP280_OSRS_MASK (0xFCU)
/** osrs fields for temperature x1 and pressure x1 (ADR-013); shared by the init and forced values below. */
#define BMP280_OSRS_X1_X1 ((uint8_t)((BMP280_OSRS_X1 << BMP280_OSRS_T_SHIFT) | (BMP280_OSRS_X1 << BMP280_OSRS_P_SHIFT)))

/**
 * ctrl_meas value written at init: temperature x1, pressure x1, sleep mode (= 0x24).
 * x1/x1 follows the "weather monitoring" use case (datasheet table 15, ADR-013); a measurement is started
 * later by switching mode to forced, so init leaves the sensor asleep.
 */
#define BMP280_CTRL_MEAS_INIT ((uint8_t)(BMP280_OSRS_X1_X1 | BMP280_MODE_SLEEP))

/**
 * config value: t_sb = 000 (unused in forced mode), filter = 000 (off), spi3w_en = 0 (I2C).
 * 0x00 is also the reset state (datasheet table 18). The filter bit codes are not listed in this datasheet
 * revision (table 6 gives coefficients only); "000 = off" is taken from the reset state, not from a code table.
 */
#define BMP280_CONFIG_INIT (0x00U)

/** mode[1:0] = 01: forced, one measurement then back to sleep (datasheet 3.6.2, table 10; 10 also means forced). */
#define BMP280_MODE_FORCED (0x01U)

/**
 * ctrl_meas value that starts one measurement: temperature x1, pressure x1, forced mode (= 0x25).
 * The oversampling fields are written again on purpose: an I2C write replaces the whole 8-bit register
 * (address/data pair, datasheet 5.2.1), there is no write to the 2 mode bits alone. Writing only the mode code
 * would set osrs_t = osrs_p = 000 = "skipped", and both outputs would read 0x80000.
 */
#define BMP280_CTRL_MEAS_FORCED ((uint8_t)(BMP280_OSRS_X1_X1 | BMP280_MODE_FORCED))

/** "status" register: measuring[3], im_update[0] (datasheet 4.3.3, table 19). ctrl_meas (0xF4) follows directly. */
#define BMP280_REG_STATUS (0xF3U)
/** status bit 3: 1 while a conversion runs, 0 once results are in the data registers (table 19). */
#define BMP280_STATUS_MEASURING (1U << 3U)

/** First data register: press_msb. 0xF7..0xF9 = press msb/lsb/xlsb, 0xFA..0xFC = temp msb/lsb/xlsb (3.9). */
#define BMP280_REG_DATA_START (0xF7U)
/** Data block length: 3 pressure + 3 temperature bytes, read in one burst (datasheet 3.9). */
#define BMP280_DATA_LEN (6U)

/**
 * @brief Read @p len consecutive registers starting at @p reg.
 *
 * I2C read sequence (datasheet 5.2.2): START, addr+W, reg, repeated START, addr+R, data..., STOP.
 * i2c_master_transmit_receive() does exactly this in one call.
 * All register reads go through this function. The driver tests replace the i2c_master_* functions at link time
 * (test/components/fake_i2c, ADR-024).
 *
 * Implements: SRS-BMP-006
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
 * @brief Write one register.
 *
 * I2C write sequence (datasheet 5.2.1): START, addr+W, reg, value, STOP. The sensor expects register
 * address / data pairs and does not auto-increment on writes, so one call writes exactly one register.
 * Second and last bus seam next to read_regs().
 *
 * Implements: SRS-BMP-006
 *
 * @return ESP_OK, or the error of i2c_master_transmit() (ESP_ERR_INVALID_RESPONSE on NACK, ESP_ERR_TIMEOUT).
 */
static esp_err_t write_reg(const bmp280_t *sensor, uint8_t reg, uint8_t value)
{
    const uint8_t buf[2] = {reg, value};
    /* Local copy of the handle: see read_regs() (Cppcheck Rule 11.8 report). */
    i2c_master_dev_handle_t dev = sensor->dev;

    return i2c_master_transmit(dev, buf, sizeof(buf), (int)sensor->timeout_ms);
}

/**
 * @brief Put the sensor to sleep with the init settings and verify them by reading back.
 *
 * Order matters: writes to "config" may be ignored in normal mode (datasheet 4.3.5), and an ESP32 reset does not
 * power-cycle the sensor, so it can still be in normal mode from an earlier firmware. Sleep first, then config.
 *
 * Implements: SRS-BMP-003
 *
 * @return ESP_OK, the I2C error of the first failing transfer, or ESP_ERR_INVALID_RESPONSE if a read-back
 *         value differs from what was written.
 */
static esp_err_t configure(const bmp280_t *sensor)
{
    esp_err_t err = write_reg(sensor, BMP280_REG_CTRL_MEAS, BMP280_CTRL_MEAS_INIT);

    if (err == ESP_OK) {
        err = write_reg(sensor, BMP280_REG_CONFIG, BMP280_CONFIG_INIT);
    }

    if (err == ESP_OK) {
        uint8_t readback[2] = {0}; /* [0] = ctrl_meas (0xF4), [1] = config (0xF5) */
        err = read_regs(sensor, BMP280_REG_CTRL_MEAS, readback, sizeof(readback));

        if ((err == ESP_OK) && ((readback[0] != BMP280_CTRL_MEAS_INIT) || (readback[1] != BMP280_CONFIG_INIT))) {
            err = ESP_ERR_INVALID_RESPONSE;
            /* The caller logs only the error code; the bytes show which register differed and how. */
            // cppcheck-suppress [misra-c2012-10.1, misra-c2012-10.4] ; Deviation DEV-002: ESP-IDF log macro
            ESP_LOGE(TAG, "init: read-back mismatch ctrl_meas=0x%02x expected=0x%02x config=0x%02x expected=0x%02x",
                     (unsigned)readback[0], (unsigned)BMP280_CTRL_MEAS_INIT, (unsigned)readback[1],
                     (unsigned)BMP280_CONFIG_INIT);
        }
    }

    return err;
}

/**
 * @brief Combine two bytes stored LSB first into an unsigned 16-bit value.
 *
 * Implements: SRS-BMP-002
 *
 * @param[in] buf Points at the LSB; buf[1] is the MSB. Caller guarantees 2 readable bytes.
 */
static uint16_t le_u16(const uint8_t *buf)
{
    /* Widen before shifting: an 8-bit value shifted by 8 would exceed its essential type (MISRA 12.2). */
    return (uint16_t)(((uint16_t)buf[1] << 8U) | (uint16_t)buf[0]);
}

/**
 * @brief Combine two bytes stored LSB first into a signed 16-bit value (two's complement on the wire).
 *
 * Implements: SRS-BMP-002
 *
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
 *
 * Implements: SRS-BMP-002
 *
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

/* Implements: SRS-BMP-001, SRS-BMP-004, SRS-BMP-005 */
esp_err_t bmp280_init(bmp280_t *sensor, const bmp280_config_t *cfg)
{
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

                    err = configure(sensor);
                    if (err != ESP_OK) {
                        // cppcheck-suppress [misra-c2012-10.1, misra-c2012-10.4] ; Deviation DEV-002: ESP-IDF log macro
                        ESP_LOGE(TAG, "init: configure failed addr=0x%02x (err=%s/0x%x)", (unsigned)cfg->addr,
                                 esp_err_to_name(err), (unsigned)err);
                    } else {
                        // cppcheck-suppress [misra-c2012-10.1, misra-c2012-10.4] ; Deviation DEV-002: ESP-IDF log macro
                        ESP_LOGI(TAG, "init: configured ctrl_meas=0x%02x config=0x%02x mode=sleep",
                                 (unsigned)BMP280_CTRL_MEAS_INIT, (unsigned)BMP280_CONFIG_INIT);
                    }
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

/**
 * @brief Combine msb, lsb and xlsb[7:4] into a right-aligned 20-bit value (datasheet tables 24 and 25).
 * @param[in] buf Points at the msb register; buf[1] = lsb, buf[2] = xlsb. Caller guarantees 3 readable bytes.
 */
static int32_t decode_20bit(const uint8_t *buf)
{
    const uint32_t value = (((uint32_t)buf[0] << 12U) | ((uint32_t)buf[1] << 4U)) | ((uint32_t)buf[2] >> 4U);

    return (int32_t)value; /* At most 0xFFFFF: fits in int32_t. */
}

/* Implements: SRS-BMP-005, SRS-BMP-007 */
esp_err_t bmp280_start_measurement(const bmp280_t *sensor)
{
    esp_err_t err;

    if (sensor == NULL) {
        err = ESP_ERR_INVALID_ARG;
    } else if (sensor->dev == NULL) {
        err = ESP_ERR_INVALID_STATE; /* bmp280_init() failed or was not called. */
    } else {
        err = write_reg(sensor, BMP280_REG_CTRL_MEAS, BMP280_CTRL_MEAS_FORCED);
    }

    return err;
}

/*
 * Implements: SRS-BMP-005, SRS-BMP-008, SRS-BMP-009
 *
 * Freshness marker = the mode bits of ctrl_meas. bmp280_start_measurement() writes mode = forced, and the sensor
 * itself returns to sleep (mode = 00) when the conversion is done (datasheet 3.6.2), so mode == sleep after a start
 * means this conversion finished. A data value cannot be the marker: 0x80000 ("skipped", tables 4-5) is also a valid
 * x1 result (21.33 degC with this part's calibration, review R-01 2026-12-02), and "measuring == 0" alone is also
 * true before the conversion has started (review R-02).
 */
esp_err_t bmp280_read_raw(const bmp280_t *sensor, bmp280_raw_t *raw)
{
    esp_err_t err;

    if ((sensor == NULL) || (raw == NULL)) {
        err = ESP_ERR_INVALID_ARG;
    } else if (sensor->dev == NULL) {
        err = ESP_ERR_INVALID_STATE;
    } else {
        uint8_t state[2] = {0}; /* [0] = status (0xF3), [1] = ctrl_meas (0xF4): one burst, one point in time. */
        err = read_regs(sensor, BMP280_REG_STATUS, state, sizeof(state));

        if (err == ESP_OK) {
            if ((state[1] & BMP280_OSRS_MASK) != BMP280_OSRS_X1_X1) {
                /* Settings lost: the sensor was reset (power-on reset value of ctrl_meas is 0x00, table 18) or the
                 * bus returned garbage. The next start writes the oversampling fields again. */
                err = ESP_ERR_INVALID_RESPONSE;
            } else if (((state[1] & BMP280_MODE_MASK) != BMP280_MODE_SLEEP) ||
                       ((state[0] & BMP280_STATUS_MEASURING) != 0U)) {
                err = ESP_ERR_NOT_FINISHED;
            } else {
                /* Back in sleep and not measuring: the conversion is done, read the data below. */
            }
        }

        if (err == ESP_OK) {
            uint8_t data[BMP280_DATA_LEN] = {0}; /* [0..2] = press msb/lsb/xlsb, [3..5] = temp msb/lsb/xlsb */
            err = read_regs(sensor, BMP280_REG_DATA_START, data, sizeof(data));

            if (err == ESP_OK) {
                raw->adc_p = decode_20bit(&data[0]);
                raw->adc_t = decode_20bit(&data[3]);
            }
        }
    }

    return err;
}

/* Implements: SRS-BMP-005, SRS-BMP-011 */
esp_err_t bmp280_compensate(const bmp280_t *sensor, const bmp280_raw_t *raw, bmp280_measurement_t *out)
{
    esp_err_t err;

    if ((sensor == NULL) || (raw == NULL) || (out == NULL)) {
        err = ESP_ERR_INVALID_ARG;
    } else if (sensor->dev == NULL) {
        err = ESP_ERR_INVALID_STATE; /* No init, so no valid calibration data. */
    } else {
        int32_t t_fine = 0;
        const int32_t temp = bmp280_comp_temperature(&sensor->calib, raw->adc_t, &t_fine);
        const uint32_t press = bmp280_comp_pressure(&sensor->calib, raw->adc_p, t_fine);

        if (press == 0U) {
            err = ESP_ERR_INVALID_RESPONSE; /* Divisor 0 or out-of-range result: no valid pressure. */
        } else {
            out->temp_centi_c = temp;
            out->press_q24_8_pa = press;
            err = ESP_OK;
        }
    }

    return err;
}
