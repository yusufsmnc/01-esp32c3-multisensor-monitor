/**
 * @file app_config.h
 * @brief Application-wide configuration constants (no magic numbers in code).
 */
#ifndef APP_CONFIG_H
#define APP_CONFIG_H

#include <stdint.h>

/** Period of the "alive" heartbeat log, in milliseconds. */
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

#endif /* APP_CONFIG_H */
