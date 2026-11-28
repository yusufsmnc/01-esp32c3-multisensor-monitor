/**
 * @file app_button.c
 * @brief Push button with counter-based debounce (see app_config.h for pin and timing).
 *
 * Why polling instead of a GPIO interrupt: a bouncing contact fires many
 * interrupts per press, and the debounce still needs a time base. Sampling at
 * a fixed period gives a bounded, predictable CPU cost and keeps all logic in
 * task context (no ISR, no shared state).
 */
#include "app_button.h"

#include <stdbool.h>
#include <stdint.h>

#include "driver/gpio.h"
#include "esp_log.h"

#include "app_config.h"

static bool s_initialized = false;
static bool s_stable_pressed = false; /**< Debounced state. */
static uint32_t s_diff_count = 0U;    /**< Consecutive samples that differ from the stable state. */

esp_err_t app_button_init(void)
{
    /* Block scope: only this function logs (MISRA Rule 8.9). */
    static const char *const TAG = "button";

    /* The board already has a 10 kOhm pull-up on GPIO9; the internal pull-up
     * is enabled as well so the input never floats if a board revision lacks it. */
    const gpio_config_t cfg = {
        .pin_bit_mask = (1ULL << (uint32_t)APP_BUTTON_GPIO),
        .mode = GPIO_MODE_INPUT,
        .pull_up_en = GPIO_PULLUP_ENABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE,
    };
    const esp_err_t err = gpio_config(&cfg);

    if (err == ESP_OK) {
        /* Start from the real pin state so a button held at boot is not
         * reported as a press. */
        s_stable_pressed = (gpio_get_level(APP_BUTTON_GPIO) == APP_BUTTON_ACTIVE_LEVEL);
        s_diff_count = 0U;
        s_initialized = true;
        // cppcheck-suppress [misra-c2012-10.1, misra-c2012-10.4] ; Deviation DEV-002: ESP-IDF log macro
        ESP_LOGI(TAG, "init: gpio=%d active_level=%d debounce_ms=%u pressed=%d", (int)APP_BUTTON_GPIO,
                 APP_BUTTON_ACTIVE_LEVEL, (unsigned)(APP_BUTTON_DEBOUNCE_SAMPLES * APP_LOOP_PERIOD_MS),
                 s_stable_pressed ? 1 : 0);
    } else {
        // cppcheck-suppress [misra-c2012-10.1, misra-c2012-10.4] ; Deviation DEV-002: ESP-IDF log macro
        ESP_LOGE(TAG, "init: gpio config failed (err=%s/0x%x)", esp_err_to_name(err), (unsigned)err);
    }

    return err;
}

app_button_event_t app_button_poll(void)
{
    app_button_event_t evt = APP_BUTTON_EVT_NONE;

    if (s_initialized) {
        const bool raw_pressed = (gpio_get_level(APP_BUTTON_GPIO) == APP_BUTTON_ACTIVE_LEVEL);

        if (raw_pressed == s_stable_pressed) {
            /* Any bounce back to the stable level restarts the count. */
            s_diff_count = 0U;
        } else {
            s_diff_count++;
            if (s_diff_count >= APP_BUTTON_DEBOUNCE_SAMPLES) {
                s_stable_pressed = raw_pressed;
                s_diff_count = 0U;
                evt = s_stable_pressed ? APP_BUTTON_EVT_PRESSED : APP_BUTTON_EVT_RELEASED;
            }
        }
    }

    return evt;
}
