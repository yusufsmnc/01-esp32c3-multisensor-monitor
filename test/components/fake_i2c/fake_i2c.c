/**
 * @file fake_i2c.c
 * @brief Simulated I2C bus, see fake_i2c.h.
 */
#include "fake_i2c.h"

#include <stdbool.h>
#include <string.h>

#define FAKE_REG_COUNT     (256U)
#define FAKE_MAX_TRANSFERS (1024U) /* More than any driver call sequence under test needs. */
#define FAKE_GARBAGE       (0xA5)

typedef struct {
    uint8_t regs[FAKE_REG_COUNT];
    bool stuck[FAKE_REG_COUNT];
    uint32_t fail_at; /* 0 = no transfer fails */
    esp_err_t fail_err;
    esp_err_t add_err;
    esp_err_t rm_err;
    bool attached;
    uint32_t adds;
    i2c_device_config_t dev_cfg;
    uint32_t transfers;
    int timeouts[FAKE_MAX_TRANSFERS];
    fake_i2c_transfer_t log[FAKE_MAX_TRANSFERS];
    fake_i2c_after_transfer_t after_transfer;
    uint32_t writes;
    fake_i2c_write_t write_log[FAKE_MAX_TRANSFERS];
    uint32_t misuse;
} fake_state_t;

static fake_state_t s_fake;

/* The handle types point to structs private to ESP-IDF. Only the addresses of these objects are used. */
static uint32_t s_bus_token;
static uint32_t s_dev_token;

/* The linker resolves the names; no header declares them. */
esp_err_t __wrap_i2c_master_bus_add_device(i2c_master_bus_handle_t bus_handle, const i2c_device_config_t *dev_config,
                                           i2c_master_dev_handle_t *ret_handle);
esp_err_t __wrap_i2c_master_bus_rm_device(i2c_master_dev_handle_t handle);
esp_err_t __wrap_i2c_master_transmit(i2c_master_dev_handle_t i2c_dev, const uint8_t *write_buffer, size_t write_size,
                                     int xfer_timeout_ms);
esp_err_t __wrap_i2c_master_transmit_receive(i2c_master_dev_handle_t i2c_dev, const uint8_t *write_buffer,
                                             size_t write_size, uint8_t *read_buffer, size_t read_size,
                                             int xfer_timeout_ms);

static i2c_master_dev_handle_t fake_dev(void)
{
    return (i2c_master_dev_handle_t)(void *)&s_dev_token;
}

static esp_err_t misuse(void)
{
    s_fake.misuse++;
    return ESP_ERR_INVALID_ARG;
}

/* Count the transfer, remember its timeout, address, length and time, and return the injected error if this one must
 * fail. */
static esp_err_t begin_transfer(int timeout_ms, uint8_t reg, size_t read_len)
{
    if (s_fake.transfers >= FAKE_MAX_TRANSFERS) {
        return misuse();
    }
    s_fake.timeouts[s_fake.transfers] = timeout_ms;
    s_fake.log[s_fake.transfers] = (fake_i2c_transfer_t){.reg = reg, .read_len = read_len, .tick = xTaskGetTickCount()};
    s_fake.transfers++;

    return (s_fake.transfers == s_fake.fail_at) ? s_fake.fail_err : ESP_OK;
}

/* Let the test change registers between this transfer and the next one. */
static void end_transfer(void)
{
    if (s_fake.after_transfer != NULL) {
        s_fake.after_transfer(s_fake.transfers);
    }
}

void fake_i2c_reset(void)
{
    memset(&s_fake, 0, sizeof(s_fake)); /* ESP_OK is 0. */
}

i2c_master_bus_handle_t fake_i2c_bus(void)
{
    return (i2c_master_bus_handle_t)(void *)&s_bus_token;
}

void fake_i2c_set_reg(uint8_t reg, uint8_t value)
{
    s_fake.regs[reg] = value;
}

void fake_i2c_set_regs(uint8_t reg, const uint8_t *data, size_t len)
{
    for (size_t i = 0U; i < len; i++) {
        s_fake.regs[(reg + i) % FAKE_REG_COUNT] = data[i];
    }
}

void fake_i2c_stick_reg(uint8_t reg, uint8_t value)
{
    s_fake.regs[reg] = value;
    s_fake.stuck[reg] = true;
}

void fake_i2c_fail_transfer(uint32_t nth, esp_err_t err)
{
    s_fake.fail_at = nth;
    s_fake.fail_err = err;
}

void fake_i2c_fail_add_device(esp_err_t err)
{
    s_fake.add_err = err;
}

void fake_i2c_fail_rm_device(esp_err_t err)
{
    s_fake.rm_err = err;
}

void fake_i2c_set_after_transfer(fake_i2c_after_transfer_t callback)
{
    s_fake.after_transfer = callback;
}

fake_i2c_transfer_t fake_i2c_get_transfer(uint32_t index)
{
    const fake_i2c_transfer_t none = {0};

    return (index < s_fake.transfers) ? s_fake.log[index] : none;
}

uint32_t fake_i2c_transfer_count(void)
{
    return s_fake.transfers;
}

uint32_t fake_i2c_attached_count(void)
{
    return s_fake.attached ? 1U : 0U;
}

uint32_t fake_i2c_add_count(void)
{
    return s_fake.adds;
}

i2c_device_config_t fake_i2c_device_config(void)
{
    return s_fake.dev_cfg;
}

uint32_t fake_i2c_write_count(void)
{
    return s_fake.writes;
}

fake_i2c_write_t fake_i2c_get_write(uint32_t index)
{
    const fake_i2c_write_t none = {0};

    return (index < s_fake.writes) ? s_fake.write_log[index] : none;
}

uint32_t fake_i2c_count_other_timeouts(int timeout_ms)
{
    uint32_t count = 0U;

    for (uint32_t i = 0U; i < s_fake.transfers; i++) {
        if (s_fake.timeouts[i] != timeout_ms) {
            count++;
        }
    }

    return count;
}

uint32_t fake_i2c_misuse_count(void)
{
    return s_fake.misuse;
}

esp_err_t __wrap_i2c_master_bus_add_device(i2c_master_bus_handle_t bus_handle, const i2c_device_config_t *dev_config,
                                           i2c_master_dev_handle_t *ret_handle)
{
    if ((bus_handle != fake_i2c_bus()) || (dev_config == NULL) || (ret_handle == NULL) || s_fake.attached) {
        return misuse();
    }
    if (dev_config->scl_speed_hz == 0U) {
        return misuse(); /* The real driver rejects it too. */
    }
    if (s_fake.add_err != ESP_OK) {
        return s_fake.add_err;
    }
    s_fake.attached = true;
    s_fake.adds++;
    s_fake.dev_cfg = *dev_config;
    *ret_handle = fake_dev();

    return ESP_OK;
}

esp_err_t __wrap_i2c_master_bus_rm_device(i2c_master_dev_handle_t handle)
{
    if ((handle != fake_dev()) || !s_fake.attached) {
        return misuse();
    }
    if (s_fake.rm_err != ESP_OK) {
        return s_fake.rm_err;
    }
    s_fake.attached = false;

    return ESP_OK;
}

esp_err_t __wrap_i2c_master_transmit(i2c_master_dev_handle_t i2c_dev, const uint8_t *write_buffer, size_t write_size,
                                     int xfer_timeout_ms)
{
    /* The drivers write exactly one register per transfer: {register, value}. */
    if ((i2c_dev != fake_dev()) || !s_fake.attached || (write_buffer == NULL) || (write_size != 2U)) {
        return misuse();
    }

    const esp_err_t err = begin_transfer(xfer_timeout_ms, write_buffer[0], 0U);
    if (err == ESP_OK) {
        const uint8_t reg = write_buffer[0];

        s_fake.write_log[s_fake.writes].reg = reg;
        s_fake.write_log[s_fake.writes].value = write_buffer[1];
        s_fake.writes++;
        if (!s_fake.stuck[reg]) {
            s_fake.regs[reg] = write_buffer[1];
        }
    }
    end_transfer();

    return err;
}

esp_err_t __wrap_i2c_master_transmit_receive(i2c_master_dev_handle_t i2c_dev, const uint8_t *write_buffer,
                                             size_t write_size, uint8_t *read_buffer, size_t read_size,
                                             int xfer_timeout_ms)
{
    if ((i2c_dev != fake_dev()) || !s_fake.attached || (write_buffer == NULL) || (write_size != 1U) ||
        (read_buffer == NULL) || (read_size == 0U)) {
        return misuse();
    }

    const esp_err_t err = begin_transfer(xfer_timeout_ms, write_buffer[0], read_size);
    if (err != ESP_OK) {
        memset(read_buffer, FAKE_GARBAGE, read_size);
    } else {
        for (size_t i = 0U; i < read_size; i++) {
            read_buffer[i] = s_fake.regs[(write_buffer[0] + i) % FAKE_REG_COUNT];
        }
    }
    end_transfer();

    return err;
}
