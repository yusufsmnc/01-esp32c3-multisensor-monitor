/**
 * @file fake_i2c.h
 * @brief Simulated I2C bus with one register-based device, for driver tests without hardware.
 *
 * Replaces the four i2c_master_* functions the sensor drivers call (linker option --wrap, see CMakeLists.txt).
 * The device is a plain 256-byte register map with address auto-increment on reads. It has no sensor behaviour of its
 * own: a test sets the registers a real sensor would show.
 *
 * Not simulated: electrical faults, clock stretching, real timeouts. Those stay board tests.
 */
#ifndef FAKE_I2C_H
#define FAKE_I2C_H

#include <stddef.h>
#include <stdint.h>

#include "driver/i2c_master.h"
#include "esp_err.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

/** One register write seen on the bus. */
typedef struct {
    uint8_t reg;
    uint8_t value;
} fake_i2c_write_t;

/** One transfer seen on the bus, also a failed one. */
typedef struct {
    uint8_t reg;     /**< First register. */
    size_t read_len; /**< Bytes read; 0 for a write. */
    TickType_t tick; /**< FreeRTOS tick count at the start of the transfer. */
} fake_i2c_transfer_t;

/** Called after every transfer with its number (1 = first). May set registers, must not start a transfer. */
typedef void (*fake_i2c_after_transfer_t)(uint32_t nth);

/** Clear registers, injected faults, counters and the attached device. Call before every test. */
void fake_i2c_reset(void);

/** Non-NULL bus handle to put into a driver config. Only the fake functions may use it. */
i2c_master_bus_handle_t fake_i2c_bus(void);

/** Set @p len registers starting at @p reg, without counting as a bus transfer. */
void fake_i2c_set_regs(uint8_t reg, const uint8_t *data, size_t len);

/** Set one register, without counting as a bus transfer. */
void fake_i2c_set_reg(uint8_t reg, uint8_t value);

/** Give one register a fixed value that bus writes do not change (write is acknowledged but has no effect). */
void fake_i2c_stick_reg(uint8_t reg, uint8_t value);

/**
 * Make transfer number @p nth (1 = first after fake_i2c_reset()) return @p err. A failed write changes no register; a
 * failed read fills the caller's buffer with 0xA5, so a driver that uses the data anyway is noticed.
 */
void fake_i2c_fail_transfer(uint32_t nth, esp_err_t err);

/** Make i2c_master_bus_add_device() return @p err. */
void fake_i2c_fail_add_device(esp_err_t err);

/** Make i2c_master_bus_rm_device() return @p err; the device then stays attached. */
void fake_i2c_fail_rm_device(esp_err_t err);

/** Call @p callback after every transfer until fake_i2c_reset(); NULL for none. Simulates a sensor that changes. */
void fake_i2c_set_after_transfer(fake_i2c_after_transfer_t callback);

/** Transfer number @p index (0 = first); all 0 if there was no such transfer. */
fake_i2c_transfer_t fake_i2c_get_transfer(uint32_t index);

/** Number of transfers since fake_i2c_reset(), failed ones included. */
uint32_t fake_i2c_transfer_count(void);

/** Number of devices attached now (0 or 1). */
uint32_t fake_i2c_attached_count(void);

/** Number of i2c_master_bus_add_device() calls that succeeded since fake_i2c_reset(). */
uint32_t fake_i2c_add_count(void);

/** Device configuration passed to the last successful i2c_master_bus_add_device(). */
i2c_device_config_t fake_i2c_device_config(void);

/** Number of register writes that were acknowledged since fake_i2c_reset(). */
uint32_t fake_i2c_write_count(void);

/** Write number @p index (0 = first); {0, 0} if there was no such write. */
fake_i2c_write_t fake_i2c_get_write(uint32_t index);

/** Number of transfers whose timeout argument was not @p timeout_ms. */
uint32_t fake_i2c_count_other_timeouts(int timeout_ms);

/**
 * Number of calls outside what this fake supports; each returns ESP_ERR_INVALID_ARG and is not counted as a transfer:
 * - wrong bus handle, wrong or removed device handle (undefined behaviour in the real driver), NULL pointer;
 * - SCL clock 0, read length 0;
 * - valid for the real driver but not simulated: a second attached device, a write that is not {register, value}, a
 *   register address that is not one byte, more than 1024 transfers after a reset.
 */
uint32_t fake_i2c_misuse_count(void);

#endif /* FAKE_I2C_H */
