/**
 * @file app_led.h
 * @brief Status LED: hides pin number and active level from the application.
 */
#ifndef APP_LED_H
#define APP_LED_H

#include <stdbool.h>

#include "esp_err.h"

/**
 * @brief Configure the LED pin as output, LED off.
 * @return ESP_OK, or the error from the GPIO driver.
 */
esp_err_t app_led_init(void);

/**
 * @brief Switch the LED on or off.
 * @param on true = LED on, false = LED off (active level handled internally).
 * @return ESP_OK, ESP_ERR_INVALID_STATE if app_led_init() has not succeeded,
 *         or the error from the GPIO driver.
 */
esp_err_t app_led_set(bool on);

#endif /* APP_LED_H */
