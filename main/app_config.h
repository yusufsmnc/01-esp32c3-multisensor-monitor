/**
 * @file app_config.h
 * @brief Application-wide configuration constants (no magic numbers in code).
 */
#ifndef APP_CONFIG_H
#define APP_CONFIG_H

#include <stdint.h>

/**
 * Period of the main loop, in milliseconds. Equals one FreeRTOS tick
 * (CONFIG_FREERTOS_HZ=100); the button is sampled once per loop.
 */
#define APP_LOOP_PERIOD_MS (10U)

/** Period of the "alive" heartbeat log, in milliseconds (multiple of APP_LOOP_PERIOD_MS). */
#define APP_HEARTBEAT_PERIOD_MS (1000U)

/*
 * On-board blue LED of the ESP32-C3 SuperMini (schematic: hardware/esp32c3-supermini,
 * CD2 + UR8 5.1 kOhm). The LED sits between 3.3 V and the pin, so the pin sinks
 * current: driving it LOW turns the LED on. GPIO8 is a strapping pin; the board
 * has a 10 kOhm pull-up (UR10) that keeps it HIGH during boot as required.
 * Expanded only in app_led.c, where driver/gpio.h provides GPIO_NUM_x.
 * Levels are uint32_t like the gpio_set_level() parameter (MISRA Rule 10.6).
 */
#define APP_LED_GPIO           (GPIO_NUM_8)
#define APP_LED_ACTIVE_LEVEL   ((uint32_t)0U) /**< Output level that turns the LED on. */
#define APP_LED_INACTIVE_LEVEL ((uint32_t)1U) /**< Output level that turns the LED off. */

/*
 * BOOT button of the ESP32-C3 SuperMini (schematic: K1 + UR6 10 kOhm pull-up).
 * Pressing it connects GPIO9 to GND, so LOW = pressed. GPIO9 is a strapping pin:
 * held LOW during reset it selects download mode, so it is only read after boot.
 * Level type is int, matching the gpio_get_level() return type.
 */
#define APP_BUTTON_GPIO         (GPIO_NUM_9)
#define APP_BUTTON_ACTIVE_LEVEL (0) /**< Input level while the button is pressed. */

/**
 * Consecutive identical samples needed to accept a new button state.
 * Debounce time = APP_BUTTON_DEBOUNCE_SAMPLES x APP_LOOP_PERIOD_MS = 30 ms.
 */
#define APP_BUTTON_DEBOUNCE_SAMPLES (3U)

#endif /* APP_CONFIG_H */
