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

/*
 * I2C bus for the BMP280 and MPU-6500 modules (pin choice: docs/adr/ADR-011). Both modules are
 * powered from 3V3 and carry their own pull-up resistors, so the internal pull-ups stay off: a
 * bus without pull-ups then fails the scan with ESP_ERR_TIMEOUT instead of half-working.
 * Expanded only in app_i2c.c, where driver/i2c_master.h provides the types.
 */
#define APP_I2C_PORT              (0) /**< I2C controller; the ESP32-C3 has only I2C0. */
#define APP_I2C_SDA_GPIO          (GPIO_NUM_6)
#define APP_I2C_SCL_GPIO          (GPIO_NUM_7)
#define APP_I2C_GLITCH_IGNORE_CNT (7U) /**< Glitch filter, I2C clock cycles (ESP-IDF default). */
#define APP_I2C_PROBE_TIMEOUT_MS  (50) /**< Per-address probe timeout; int like the driver API. */

/** 7-bit address range scanned. 0x00-0x07 and 0x78-0x7F are reserved by the I2C specification. */
#define APP_I2C_SCAN_ADDR_FIRST (0x08U)
#define APP_I2C_SCAN_ADDR_LAST  (0x77U)

/*
 * BMP280 (Step 5). Address 0x76: SDO tied to GND on the module, confirmed by the Step 4 bus scan
 * (2026-11-29). 100 kHz standard mode: the module pull-up values are not verified yet, and the
 * sensor is read a few times per second, so a faster clock buys nothing.
 */
#define APP_BMP280_ADDR       (0x76U)
#define APP_BMP280_SCL_HZ     (100000U)
#define APP_BMP280_TIMEOUT_MS (50) /**< One register transfer; int like the driver API. */

/*
 * Forced measurement (Step 5 task 3b, ADR-013): started with the heartbeat (once per second), polled in the
 * following 10 ms loops until done or until this time since the start has passed. A conversion takes at most
 * 6.4 ms at x1/x1 (datasheet table 13); 30 ms leaves margin and still detects a sensor that never finishes.
 * Elapsed time, not a loop count: after a loop overrun vTaskDelayUntil() returns at once, so several loops can run
 * within less than a millisecond (review R-02, 2026-12-02).
 */
#define APP_BMP280_READ_TIMEOUT_US (30000) /**< int64_t comparison with esp_timer_get_time() differences. */

/*
 * MPU-6500 (Step 6) on the GY-521 module, which is labelled MPU-6050 (ADR-019). Address 0x68: AD0 tied to GND on the
 * module, confirmed by the Step 4 bus scan (2026-11-29). 100 kHz for the same reason as the BMP280.
 */
#define APP_MPU6500_ADDR       (0x68U)
#define APP_MPU6500_SCL_HZ     (100000U)
#define APP_MPU6500_TIMEOUT_MS (50) /**< One register transfer; int like the driver API. */
/* Bench profile (ADR-020). Wider profile for strong motion: MPU6500_ACCEL_RANGE_16G, MPU6500_GYRO_RANGE_2000DPS.
 * Expanded only in main.c, where mpu6500.h provides the types. */
#define APP_MPU6500_ACCEL_RANGE (MPU6500_ACCEL_RANGE_8G)
#define APP_MPU6500_GYRO_RANGE  (MPU6500_GYRO_RANGE_1000DPS)

/*
 * Gyroscope zero calibration at boot (SRS-APP-008): 100 samples at 100 Hz, so the boot takes about 1 s longer per
 * attempt. A failed calibration is repeated: one boot with the board on the desk was rejected with a spread of 61
 * counts (2026-12-13). Assumed cause, not confirmed: pressing RESET moved the board.
 * The limits come from 92 samples of the project's module at rest (2026-12-13, +/-1000 deg/s): the largest spread was
 * 15 counts = 0.46 deg/s, the largest average 270 counts = 8.2 deg/s. The offset limit leaves room for the drift with
 * temperature (PS 3.1: 0.24 deg/s per degC); the typical offset in PS 3.1 is only 5 deg/s.
 */
#define APP_MPU6500_CALIB_ATTEMPTS             (5U)
#define APP_MPU6500_CALIB_SAMPLES              (100U)
#define APP_MPU6500_CALIB_MAX_SPREAD_CENTI_DPS (100)  /**< 1 deg/s. */
#define APP_MPU6500_CALIB_MAX_OFFSET_CENTI_DPS (2000) /**< 20 deg/s. */

/**
 * Earliest esp_timer time of the first I2C transfer. The MPU-6500 needs up to 100 ms after power-up for register
 * access (PS-MPU-6500A rev. 1.1, section 3.3). esp_timer starts after power-up, so the real margin is larger.
 */
#define APP_I2C_POWER_UP_US (100000)

/*
 * 16x2 LCD (Step 7), HD44780 compatible, 4-bit parallel, RW tied to GND (pin choice: docs/adr/ADR-011). The module
 * runs from 5 V and the ESP32-C3 pins are not 5 V tolerant: each of the six lines has a 10 kOhm pull-down against the
 * pull-ups inside the display (docs/hardware.md). Expanded only in main.c, where lcd1602.h provides the types.
 */
#define APP_LCD_RS_GPIO (GPIO_NUM_10)
#define APP_LCD_E_GPIO  (GPIO_NUM_5)
#define APP_LCD_D4_GPIO (GPIO_NUM_4)
#define APP_LCD_D5_GPIO (GPIO_NUM_3)
#define APP_LCD_D6_GPIO (GPIO_NUM_1)
#define APP_LCD_D7_GPIO (GPIO_NUM_0)

#endif /* APP_CONFIG_H */
