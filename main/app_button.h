/**
 * @file app_button.h
 * @brief Debounced push button, sampled periodically (no interrupt).
 */
#ifndef APP_BUTTON_H
#define APP_BUTTON_H

#include "esp_err.h"

/** Debounced state change reported by app_button_poll(). */
typedef enum {
    APP_BUTTON_EVT_NONE = 0, /**< No change since the last call. */
    APP_BUTTON_EVT_PRESSED,  /**< Button became pressed (stable). */
    APP_BUTTON_EVT_RELEASED, /**< Button became released (stable). */
} app_button_event_t;

/**
 * @brief Configure the button pin as input with pull-up.
 * @return ESP_OK, or the error from the GPIO driver.
 */
esp_err_t app_button_init(void);

/**
 * @brief Sample the pin once and run the debounce filter.
 *
 * Must be called every APP_LOOP_PERIOD_MS; the debounce time is
 * APP_BUTTON_DEBOUNCE_SAMPLES x APP_LOOP_PERIOD_MS.
 *
 * @return A press/release event when the debounced state changes,
 *         APP_BUTTON_EVT_NONE otherwise (also before a successful init).
 */
app_button_event_t app_button_poll(void);

#endif /* APP_BUTTON_H */
