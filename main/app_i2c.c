/**
 * @file app_i2c.c
 * @brief I2C master bus and address scan (see app_config.h for pins and timing).
 */
#include "app_i2c.h"

#include <stdbool.h>
#include <stddef.h>
#include <inttypes.h>

#include "driver/i2c_master.h"
#include "esp_log.h"

#include "app_config.h"

static const char *const TAG = "i2c";

/* Bus handle; NULL until app_i2c_init() succeeds. Only the main task uses it (no ISR, no other task). */
static i2c_master_bus_handle_t s_bus = NULL;

esp_err_t app_i2c_init(void)
{
    /* Unset fields are 0: default interrupt priority, synchronous (blocking) transfers. */
    const i2c_master_bus_config_t cfg = {.i2c_port = APP_I2C_PORT,
                                         .sda_io_num = APP_I2C_SDA_GPIO,
                                         .scl_io_num = APP_I2C_SCL_GPIO,
                                         .glitch_ignore_cnt = APP_I2C_GLITCH_IGNORE_CNT,
                                         .clk_source = I2C_CLK_SRC_DEFAULT,
                                         .flags = {.enable_internal_pullup = false}};

    /* No ESP_ERROR_CHECK: a missing sensor bus must not reset the board.
     * Deviation DEV-003: the driver allocates the bus object on the heap here (once, at boot). */
    const esp_err_t err = i2c_new_master_bus(&cfg, &s_bus);

    if (err == ESP_OK) {
        // cppcheck-suppress [misra-c2012-10.1, misra-c2012-10.4] ; Deviation DEV-002: ESP-IDF log macro
        ESP_LOGI(TAG, "init: sda=%d scl=%d port=%d", (int)APP_I2C_SDA_GPIO, (int)APP_I2C_SCL_GPIO, (int)APP_I2C_PORT);
    } else {
        // cppcheck-suppress [misra-c2012-10.1, misra-c2012-10.4] ; Deviation DEV-002: ESP-IDF log macro
        ESP_LOGE(TAG, "init: bus create failed (err=%s/0x%x)", esp_err_to_name(err), (unsigned)err);
    }

    return err;
}

esp_err_t app_i2c_scan(uint32_t *found_count)
{
    esp_err_t err = ESP_OK;

    if (found_count == NULL) {
        err = ESP_ERR_INVALID_ARG;
    } else if (s_bus == NULL) {
        err = ESP_ERR_INVALID_STATE;
    } else {
        uint32_t count = 0U;                     /* Devices found so far. */
        uint16_t addr = APP_I2C_SCAN_ADDR_FIRST; /* Address being probed. */

        /* while, not for: the loop also stops on the first probe error, and MISRA Rule 14.2 does not
         * allow a for condition to test an object that the body modifies (err). */
        while ((addr <= APP_I2C_SCAN_ADDR_LAST) && (err == ESP_OK)) {
            const esp_err_t probe_err = i2c_master_probe(s_bus, addr, APP_I2C_PROBE_TIMEOUT_MS);

            if (probe_err == ESP_OK) {
                count++;
                // cppcheck-suppress [misra-c2012-10.1, misra-c2012-10.4] ; Deviation DEV-002: ESP-IDF log macro
                ESP_LOGI(TAG, "scan: found addr=0x%02x", (unsigned)addr);
            } else if (probe_err == ESP_ERR_NOT_FOUND) {
                /* NACK: no device at this address. Expected for most addresses, keep scanning. */
            } else {
                /* Timeout or bus error: the bus is stuck, probing further would only add timeouts. */
                err = probe_err;
                // cppcheck-suppress [misra-c2012-10.1, misra-c2012-10.4] ; Deviation DEV-002: ESP-IDF log macro
                ESP_LOGE(TAG, "scan: probe failed addr=0x%02x (err=%s/0x%x)", (unsigned)addr, esp_err_to_name(err),
                         (unsigned)err);
            }
            addr++;
        }

        if (err == ESP_OK) {
            *found_count = count;
            // cppcheck-suppress [misra-c2012-10.1, misra-c2012-10.4] ; Deviation DEV-002: ESP-IDF log macro
            ESP_LOGI(TAG, "scan: done found=%" PRIu32, count);
        }
    }

    return err;
}

i2c_master_bus_handle_t app_i2c_get_bus(void)
{
    return s_bus;
}
