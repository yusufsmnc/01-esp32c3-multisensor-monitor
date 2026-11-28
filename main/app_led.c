/**
 * @file app_led.c
 * @brief Status LED on a single GPIO (see app_config.h for pin and active level).
 */
#include "app_led.h"

#include <stdint.h>

#include "driver/gpio.h"
#include "esp_log.h"

#include "app_config.h"

static bool s_initialized = false;

esp_err_t app_led_init(void)
{
    /* Block scope: only this function logs (MISRA Rule 8.9). */
    static const char *const TAG = "led";

    /* Latch the "off" level before the output driver is enabled: the output
     * register resets to 0, which would flash an active-low LED at boot. */
    esp_err_t err = gpio_set_level(APP_LED_GPIO, APP_LED_INACTIVE_LEVEL);

    if (err == ESP_OK) {
        const gpio_config_t cfg = {
            .pin_bit_mask = (1ULL << (uint32_t)APP_LED_GPIO),
            .mode = GPIO_MODE_OUTPUT,
            .pull_up_en = GPIO_PULLUP_DISABLE,
            .pull_down_en = GPIO_PULLDOWN_DISABLE,
            .intr_type = GPIO_INTR_DISABLE,
        };
        err = gpio_config(&cfg);
    }

    if (err == ESP_OK) {
        s_initialized = true;
        // cppcheck-suppress [misra-c2012-10.1, misra-c2012-10.4] ; Deviation DEV-002: ESP-IDF log macro
        ESP_LOGI(TAG, "init: gpio=%d active_level=%u", (int)APP_LED_GPIO, (unsigned)APP_LED_ACTIVE_LEVEL);
    } else {
        // cppcheck-suppress [misra-c2012-10.1, misra-c2012-10.4] ; Deviation DEV-002: ESP-IDF log macro
        ESP_LOGE(TAG, "init: gpio config failed (err=%s/0x%x)", esp_err_to_name(err), (unsigned)err);
    }

    return err;
}

esp_err_t app_led_set(bool on)
{
    esp_err_t err = ESP_ERR_INVALID_STATE;

    if (s_initialized) {
        const uint32_t level = on ? APP_LED_ACTIVE_LEVEL : APP_LED_INACTIVE_LEVEL;
        err = gpio_set_level(APP_LED_GPIO, level);
    }

    return err;
}
