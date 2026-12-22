/**
 * @file main.c
 * @brief Level 1 (Steps 1-7): boot banner, heartbeat log + LED blink, debounced button, I2C bus scan,
 *        BMP280 forced measurement (compensated temperature and pressure) and MPU-6500 acceleration
 *        and angular rate, both once per second, and page 1 (temperature, pressure, sensor states) on the LCD.
 *
 * Log format (docs/logging.md): the module is the ESP-IDF TAG, the message is
 * "event: detail key=value ... (err=NAME/0xHEX)".
 *
 * Verifies the toolchain, flashing over USB-Serial/JTAG and the log console.
 * The reset reason is printed at boot so that an unexpected reset loop can be
 * diagnosed from the log alone.
 *
 * Implements: SRS-NFR-001, SRS-NFR-002 (whole file)
 */
#include <inttypes.h>
#include <stdbool.h>
#include <stdint.h>

#include "esp_app_desc.h"
#include "esp_chip_info.h"
#include "esp_err.h"
#include "esp_flash.h"
#include "esp_log.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include "app_button.h"
#include "app_config.h"
#include "app_i2c.h"
#include "app_led.h"
#include "bmp280.h"
#include "lcd1602.h"
#include "lcd_page.h"
#include "mpu6500.h"

static const char *const TAG = "app";

/* The heartbeat runs every HEARTBEAT_LOOPS iterations of the 10 ms main loop. */
_Static_assert((APP_HEARTBEAT_PERIOD_MS % APP_LOOP_PERIOD_MS) == 0U,
               "heartbeat period must be a multiple of the loop period");
_Static_assert((LCD_PAGE_ROWS == LCD1602_ROWS) && (LCD_PAGE_COLS == LCD1602_COLS),
               "a page must fill the display exactly");
#define HEARTBEAT_LOOPS (APP_HEARTBEAT_PERIOD_MS / APP_LOOP_PERIOD_MS)

static const char *reset_reason_to_str(esp_reset_reason_t reason)
{
    const char *str;

    switch (reason) {
        case ESP_RST_POWERON:
            str = "POWERON";
            break;
        case ESP_RST_EXT:
            str = "EXT";
            break;
        case ESP_RST_SW:
            str = "SW";
            break;
        case ESP_RST_PANIC:
            str = "PANIC";
            break;
        case ESP_RST_INT_WDT:
            str = "INT_WDT";
            break;
        case ESP_RST_TASK_WDT:
            str = "TASK_WDT";
            break;
        case ESP_RST_WDT:
            str = "WDT";
            break;
        case ESP_RST_DEEPSLEEP:
            str = "DEEPSLEEP";
            break;
        case ESP_RST_BROWNOUT:
            str = "BROWNOUT";
            break;
        case ESP_RST_USB:
            str = "USB";
            break;
        default:
            /* Any other value is reported numerically by the caller. */
            str = "OTHER";
            break;
    }

    return str;
}

static void log_boot_info(void)
{
    const esp_app_desc_t *app = esp_app_get_description();
    // cppcheck-suppress [misra-c2012-10.1, misra-c2012-10.4] ; Deviation DEV-002: ESP-IDF log macro
    ESP_LOGI(TAG, "boot: fw=%s idf=%s built=%s %s", app->version, app->idf_ver, app->date, app->time);

    esp_chip_info_t chip;
    esp_chip_info(&chip);
    // cppcheck-suppress [misra-c2012-10.1, misra-c2012-10.4] ; Deviation DEV-002: ESP-IDF log macro
    ESP_LOGI(TAG, "chip: model=%d rev=v%u.%u cores=%u", (int)chip.model, (unsigned)(chip.revision / 100U),
             (unsigned)(chip.revision % 100U), (unsigned)chip.cores);

    uint32_t flash_size = 0U;
    esp_err_t err = esp_flash_get_size(NULL, &flash_size);
    if (err == ESP_OK) {
        // cppcheck-suppress [misra-c2012-10.1, misra-c2012-10.4] ; Deviation DEV-002: ESP-IDF log macro
        ESP_LOGI(TAG, "flash: size_bytes=%" PRIu32, flash_size);
    } else {
        /* Not fatal: the heartbeat still proves the system is running. */
        // cppcheck-suppress [misra-c2012-10.1, misra-c2012-10.4] ; Deviation DEV-002: ESP-IDF log macro
        ESP_LOGW(TAG, "flash: size read failed (err=%s/0x%x)", esp_err_to_name(err), (unsigned)err);
    }

    esp_reset_reason_t reason = esp_reset_reason();
    // cppcheck-suppress [misra-c2012-10.1, misra-c2012-10.4] ; Deviation DEV-002: ESP-IDF log macro
    ESP_LOGI(TAG, "reset: reason=%s code=%d", reset_reason_to_str(reason), (int)reason);
}

/* Logs a debounced button event with the press count or the hold time. */
static void handle_button_event(app_button_event_t evt)
{
    /* Kept across calls. Only the main task calls this function (no ISR), so no protection is needed. */
    static int64_t s_press_start_us = 0; /* Time of the last PRESSED event. */
    static bool s_press_timed = false;   /* True while s_press_start_us belongs to the current press. */

    if (evt == APP_BUTTON_EVT_PRESSED) {
        /* Static, so the count survives across calls; declared here because only this branch uses it. */
        static uint32_t s_presses = 0U; /* Debounced presses since boot. */
        s_presses++;
        s_press_start_us = esp_timer_get_time();
        s_press_timed = true;
        // cppcheck-suppress [misra-c2012-10.1, misra-c2012-10.4] ; Deviation DEV-002: ESP-IDF log macro
        ESP_LOGI(TAG, "button: pressed presses=%" PRIu32, s_presses);
    } else if (evt == APP_BUTTON_EVT_RELEASED) {
        if (s_press_timed) {
            const int64_t held_ms = (esp_timer_get_time() - s_press_start_us) / 1000;
            // cppcheck-suppress [misra-c2012-10.1, misra-c2012-10.4] ; Deviation DEV-002: ESP-IDF log macro
            ESP_LOGI(TAG, "button: released held_ms=%" PRId64, held_ms);
        } else {
            /* Held since boot: app_button_init() starts from the real pin state, so no PRESSED event was
             * reported and the start of the press is unknown. */
            // cppcheck-suppress [misra-c2012-10.1, misra-c2012-10.4] ; Deviation DEV-002: ESP-IDF log macro
            ESP_LOGI(TAG, "button: released held_ms=unknown");
        }
        s_press_timed = false;
    } else {
        /* APP_BUTTON_EVT_NONE: nothing to do. */
    }
}

/**
 * Calibrates the gyroscope zero at boot. Blocks for about 1 s per attempt, before the main loop starts.
 * A rejected calibration (sensor moved) and a failed I2C transfer are repeated. The driver logs every attempt.
 * Returns false if no attempt succeeded: the offset stays 0 and the data is still usable, marked calibrated=0.
 * Implements: SRS-APP-008 */
static bool mpu_calibrate(mpu6500_t *mpu)
{
    const mpu6500_gyro_calib_config_t cfg = {.samples = APP_MPU6500_CALIB_SAMPLES,
                                             .max_spread_centi_dps = APP_MPU6500_CALIB_MAX_SPREAD_CENTI_DPS,
                                             .max_offset_centi_dps = APP_MPU6500_CALIB_MAX_OFFSET_CENTI_DPS};
    esp_err_t err = ESP_FAIL;
    uint32_t attempts = 0U;

    while ((err != ESP_OK) && (attempts < APP_MPU6500_CALIB_ATTEMPTS)) {
        err = mpu6500_calibrate_gyro(mpu, &cfg);
        attempts++;
    }

    if (err != ESP_OK) {
        // cppcheck-suppress [misra-c2012-10.1, misra-c2012-10.4] ; Deviation DEV-002: ESP-IDF log macro
        ESP_LOGW(TAG, "mpu6500: not calibrated attempts=%" PRIu32 " (err=%s/0x%x)", attempts, esp_err_to_name(err),
                 (unsigned)err);
    }

    return (err == ESP_OK);
}

/**
 * Reads one MPU-6500 sample, converts it and logs it. Called with every heartbeat; blocks for two I2C transfers.
 * A failed read is logged and dropped, the next heartbeat reads again.
 * calibrated: whether the boot calibration succeeded; only logged.
 * Returns the state for the LCD: LCD_PAGE_OK or LCD_PAGE_ERR.
 * Implements: SRS-APP-006, SRS-APP-007, SRS-APP-008, SRS-APP-012 */
static lcd_page_state_t mpu_sample(const mpu6500_t *mpu, bool calibrated)
{
    mpu6500_raw_t raw = {0};
    mpu6500_sample_t sample = {0};
    const char *step = "read";
    esp_err_t err = mpu6500_read_raw(mpu, &raw);

    if (err == ESP_OK) {
        step = "convert";
        err = mpu6500_convert(mpu, &raw, &sample);
    }

    if (err == ESP_OK) {
        /* The raw counts (without offset correction) stay in the log so that the conversion can be recomputed on a PC
         * from the same input. */
        // cppcheck-suppress [misra-c2012-10.1, misra-c2012-10.4] ; Deviation DEV-002: ESP-IDF log macro
        ESP_LOGI(TAG,
                 "mpu6500: sample accel_x_mg=%" PRId32 " accel_y_mg=%" PRId32 " accel_z_mg=%" PRId32
                 " gyro_x_centi_dps=%" PRId32 " gyro_y_centi_dps=%" PRId32 " gyro_z_centi_dps=%" PRId32
                 " calibrated=%d",
                 sample.accel_x_mg, sample.accel_y_mg, sample.accel_z_mg, sample.gyro_x_centi_dps,
                 sample.gyro_y_centi_dps, sample.gyro_z_centi_dps, calibrated ? 1 : 0);
        // cppcheck-suppress [misra-c2012-10.1, misra-c2012-10.4] ; Deviation DEV-002: ESP-IDF log macro
        ESP_LOGI(TAG, "mpu6500: raw accel_x=%d accel_y=%d accel_z=%d gyro_x=%d gyro_y=%d gyro_z=%d", (int)raw.accel_x,
                 (int)raw.accel_y, (int)raw.accel_z, (int)raw.gyro_x, (int)raw.gyro_y, (int)raw.gyro_z);
    } else {
        // cppcheck-suppress [misra-c2012-10.1, misra-c2012-10.4] ; Deviation DEV-002: ESP-IDF log macro
        ESP_LOGW(TAG, "mpu6500: %s failed (err=%s/0x%x)", step, esp_err_to_name(err), (unsigned)err);
    }

    return (err == ESP_OK) ? LCD_PAGE_OK : LCD_PAGE_ERR;
}

/**
 * Forced-measurement bookkeeping of the main loop (Step 5 task 3b).
 * Deviation DEV-004 (rules S1, F5): state in flags and no retry -> degraded step until the system-mode state
 * machine of Step 8 replaces this struct.
 */
typedef struct {
    bmp280_t dev;     /**< Driver instance. */
    bool ok;          /**< bmp280_init() returned ESP_OK; nothing else runs otherwise. */
    bool pending;     /**< A measurement was started and its result is not read yet. */
    uint32_t tries;   /**< Read attempts for the pending measurement (logged only). */
    int64_t start_us; /**< esp_timer time of the start: read timeout and start-to-result time in the log. */
} app_bmp_t;

/* Starts a forced measurement unless one is still pending. Called with the heartbeat.
 * Blocks for one I2C write (at most APP_BMP280_TIMEOUT_MS on a stuck bus). A failed start sets the LCD state to ERR.
 * Implements: SRS-APP-001, SRS-APP-003, SRS-APP-012 */
static void bmp_start(app_bmp_t *bmp, lcd_page1_t *page)
{
    if (bmp->ok && !bmp->pending) {
        const esp_err_t err = bmp280_start_measurement(&bmp->dev);

        if (err == ESP_OK) {
            bmp->pending = true;
            bmp->tries = 0U;
            bmp->start_us = esp_timer_get_time();
        } else {
            page->bmp_state = LCD_PAGE_ERR;
            // cppcheck-suppress [misra-c2012-10.1, misra-c2012-10.4] ; Deviation DEV-002: ESP-IDF log macro
            ESP_LOGW(TAG, "bmp280: start failed (err=%s/0x%x)", esp_err_to_name(err), (unsigned)err);
        }
    }
}

/* Polls the pending measurement until it is done or APP_BMP280_READ_TIMEOUT_US has passed since the start.
 * Called every 10 ms loop; does not wait for the conversion, but blocks for up to two I2C transfers
 * (at most 2 x APP_BMP280_TIMEOUT_MS on a stuck bus). Stores the result, value or error, for the LCD in page.
 * Implements: SRS-APP-002, SRS-APP-003, SRS-APP-004, SRS-APP-012 */
static void bmp_poll(app_bmp_t *bmp, lcd_page1_t *page)
{
    if (bmp->pending) {
        bmp280_raw_t raw = {0};
        const esp_err_t err = bmp280_read_raw(&bmp->dev, &raw);
        /* Measured after the read, so a slow transfer counts towards the timeout. */
        const int64_t wait_us = esp_timer_get_time() - bmp->start_us;

        bmp->tries++;
        if (err == ESP_OK) {
            bmp280_measurement_t meas = {0};
            const esp_err_t comp_err = bmp280_compensate(&bmp->dev, &raw, &meas);

            bmp->pending = false;
            if (comp_err == ESP_OK) {
                /* Integer log (no float): 0.01 degC and whole Pa (Q24.8 >> 8). Raw values stay in the line so a PC
                 * tool can recompute the result from the same input (task 3c verification). */
                const uint32_t press_pa = meas.press_q24_8_pa >> BMP280_PRESS_FRAC_BITS;

                page->temp_centi_c = meas.temp_centi_c;
                page->press_pa = press_pa;
                page->bmp_state = LCD_PAGE_OK;
                // cppcheck-suppress [misra-c2012-10.1, misra-c2012-10.4] ; Deviation DEV-002: ESP-IDF log macro
                ESP_LOGI(TAG,
                         "bmp280: sample temp_centi_c=%" PRId32 " press_pa=%" PRIu32 " adc_t=%" PRId32 " adc_p=%" PRId32
                         " tries=%" PRIu32 " wait_us=%" PRId64,
                         meas.temp_centi_c, press_pa, raw.adc_t, raw.adc_p, bmp->tries, wait_us);
            } else {
                page->bmp_state = LCD_PAGE_ERR;
                // cppcheck-suppress [misra-c2012-10.1, misra-c2012-10.4] ; Deviation DEV-002: ESP-IDF log macro
                ESP_LOGW(TAG, "bmp280: compensate failed adc_t=%" PRId32 " adc_p=%" PRId32 " (err=%s/0x%x)", raw.adc_t,
                         raw.adc_p, esp_err_to_name(comp_err), (unsigned)comp_err);
            }
        } else if ((err == ESP_ERR_NOT_FINISHED) && (wait_us < (int64_t)APP_BMP280_READ_TIMEOUT_US)) {
            /* Still converting: try again in the next loop. */
        } else {
            /* Timeout (still NOT_FINISHED) or a bus/sensor error. Drop this measurement; the next heartbeat
             * starts a new one. Recovery (re-init, DEGRADED mode) comes with Step 8 (DEV-004). */
            bmp->pending = false;
            page->bmp_state = LCD_PAGE_ERR;
            // cppcheck-suppress [misra-c2012-10.1, misra-c2012-10.4] ; Deviation DEV-002: ESP-IDF log macro
            ESP_LOGW(TAG, "bmp280: read failed tries=%" PRIu32 " wait_us=%" PRId64 " (err=%s/0x%x)", bmp->tries,
                     wait_us, esp_err_to_name(err), (unsigned)err);
        }
    }
}

/* Blocks until APP_I2C_POWER_UP_US after the start of esp_timer, so the slowest sensor is ready for register access.
 * Returns at once if that time has already passed. Boot only: it blocks for up to about 120 ms.
 * Implements: SRS-APP-005 */
static void wait_sensor_power_up(void)
{
    const int64_t remaining_us = (int64_t)APP_I2C_POWER_UP_US - esp_timer_get_time();

    if (remaining_us > 0) {
        /* From the tick rate, not portTICK_PERIOD_MS: that macro casts a composite expression (MISRA Rule 10.8). */
        const int64_t tick_us = 1000000 / (int64_t)configTICK_RATE_HZ;
        /* Round up, plus one tick: vTaskDelay(n) can return up to one tick early because the current tick period has
         * already partly passed. */
        const int64_t ticks = ((remaining_us + (tick_us - 1)) / tick_us) + 1;
        vTaskDelay((TickType_t)ticks);
    }
}

/* Writes page 1 to the display: 32 characters, about 2.4 ms of busy waiting by the driver's delays.
 * Returns false after an error. The caller then stops using the display: the driver would reject every further write,
 * and the same warning would repeat every second. Implements: SRS-APP-009, SRS-APP-012, SRS-APP-013 */
static bool lcd_show_page1(lcd1602_t *lcd, const lcd_page1_t *page)
{
    lcd_page_text_t text = {0};
    esp_err_t err = lcd_page1_format(page, &text);

    for (uint8_t row = 0U; (row < LCD_PAGE_ROWS) && (err == ESP_OK); row++) {
        err = lcd1602_write(lcd, row, 0U, text.line[row]);
    }
    if (err != ESP_OK) {
        // cppcheck-suppress [misra-c2012-10.1, misra-c2012-10.4] ; Deviation DEV-002: ESP-IDF log macro
        ESP_LOGW(TAG, "lcd: write failed (err=%s/0x%x)", esp_err_to_name(err), (unsigned)err);
    }

    return (err == ESP_OK);
}

/* Initialises the LCD and shows page 1 with the content given. Blocks for about 50 ms, boot only.
 * Returns false if the LCD cannot be used; the application then runs without it.
 * Implements: SRS-APP-009, SRS-APP-015 */
static bool lcd_start(lcd1602_t *lcd, const lcd_page1_t *page)
{
    const lcd1602_config_t cfg = {.pin_rs = APP_LCD_RS_GPIO,
                                  .pin_e = APP_LCD_E_GPIO,
                                  .pin_data = {APP_LCD_D4_GPIO, APP_LCD_D5_GPIO, APP_LCD_D6_GPIO, APP_LCD_D7_GPIO}};
    bool ok = (lcd1602_init(lcd, &cfg) == ESP_OK); /* Error already logged by the driver. */

    if (ok) {
        ok = lcd_show_page1(lcd, page);
    }

    return ok;
}

/**
 * ESP-IDF entry point, called once by the startup code in the main task (priority 1, stack
 * CONFIG_ESP_MAIN_TASK_STACK_SIZE). Logs the boot info, initialises the LED, button, LCD and I2C bus, waits for the
 * sensor power-up time, scans the bus once and initialises the BMP280 and the MPU-6500 incl. gyroscope calibration.
 * Then runs the 10 ms main loop forever: button sampling and BMP280 result polling every loop; every 1 s the heartbeat
 * (LED toggle + log), the start of a BMP280 forced measurement, one MPU-6500 read and one LCD refresh. Never returns.
 * Init failures are logged and the loop keeps running without that part.
 *
 * Implements: SRS-APP-001, SRS-APP-003, SRS-APP-006, SRS-APP-007, SRS-APP-008, SRS-APP-012, SRS-APP-013,
 *             SRS-APP-015
 */
// cppcheck-suppress misra-c2012-8.4 ; Deviation DEV-001: entry point called by ESP-IDF startup
void app_main(void)
{
    log_boot_info();

    /* LED and button are not essential: if one fails, keep running (the log
     * heartbeat still proves liveness) instead of aborting with ESP_ERROR_CHECK.
     * A failed button simply never reports events (app_button_poll). */
    const bool led_ok = (app_led_init() == ESP_OK);
    (void)app_button_init(); /* Result already logged by the module. */
    /* LCD (Step 7). Not essential either. Before the sensors: their init and calibration can take seconds. */
    static lcd1602_t s_lcd = {0};     /* Static storage like the sensor instances below. */
    static lcd_page1_t s_page1 = {0}; /* All zero: no measurement yet, shown as dashes. */
    bool lcd_ok = lcd_start(&s_lcd, &s_page1);
    /* I2C bus + one scan at boot (Step 4). Not essential: on failure the error is logged by the
     * module and the main loop keeps running, like the LED and button above. */
    uint32_t i2c_found = 0U;
    /* BMP280 state: static storage (no heap, not on the 4 KB task stack), block scope (MISRA Rule 8.9). */
    static app_bmp_t s_bmp = {0};
    static mpu6500_t s_mpu = {0}; /* Static for the same reasons. */
    bool mpu_ok = false;          /* Set once at boot: no reads and no repeated errors without a sensor. */
    bool mpu_calibrated = false;  /* Set once at boot by the gyroscope calibration. */
    if (app_i2c_init() == ESP_OK) {
        wait_sensor_power_up();         /* Before the scan: it already addresses the MPU-6500. */
        (void)app_i2c_scan(&i2c_found); /* Result and count already logged by the module. */

        /* BMP280 (Step 5). Not essential either: on failure the driver logs the error, leaves the sensor
         * detached, and the loop keeps running without measurements (s_bmp.ok stays false). */
        const bmp280_config_t bmp_cfg = {.bus = app_i2c_get_bus(),
                                         .addr = APP_BMP280_ADDR,
                                         .scl_speed_hz = APP_BMP280_SCL_HZ,
                                         .timeout_ms = APP_BMP280_TIMEOUT_MS};
        s_bmp.ok = (bmp280_init(&s_bmp.dev, &bmp_cfg) == ESP_OK); /* Error already logged by the driver. */

        /* MPU-6500 (Step 6). Independent of the BMP280 result: one missing sensor must not disable the other. */
        const mpu6500_config_t mpu_cfg = {.bus = app_i2c_get_bus(),
                                          .addr = APP_MPU6500_ADDR,
                                          .scl_speed_hz = APP_MPU6500_SCL_HZ,
                                          .timeout_ms = APP_MPU6500_TIMEOUT_MS,
                                          .accel_range = APP_MPU6500_ACCEL_RANGE,
                                          .gyro_range = APP_MPU6500_GYRO_RANGE};
        mpu_ok = (mpu6500_init(&s_mpu, &mpu_cfg) == ESP_OK); /* Error already logged by the driver. */
    }
    /* A failed init, also of the I2C bus, is an error; otherwise the first measurement is still to come. */
    s_page1.bmp_state = s_bmp.ok ? LCD_PAGE_NO_DATA : LCD_PAGE_ERR;
    s_page1.mpu_state = mpu_ok ? LCD_PAGE_NO_DATA : LCD_PAGE_ERR;
    /* Before the calibration, which can take several seconds: an init error must be visible at once. */
    if (lcd_ok) {
        lcd_ok = lcd_show_page1(&s_lcd, &s_page1);
    }
    if (mpu_ok) {
        mpu_calibrated = mpu_calibrate(&s_mpu);
    }
    bool led_on = false;

    /* vTaskDelayUntil keeps a fixed period independent of the loop's execution time. */
    const TickType_t loop_ticks = pdMS_TO_TICKS(APP_LOOP_PERIOD_MS);
    TickType_t last_wake = xTaskGetTickCount();
    uint32_t loops = 0U; /* Loops since the last heartbeat. */
    uint32_t count = 0U; /* Heartbeat counter. */

    for (;;) {
        /* 1) Button: sampled every loop (debounce needs a fixed sample period). */
        handle_button_event(app_button_poll());

        /* 2) BMP280: poll the measurement started by an earlier heartbeat (no waiting for the conversion). Runs
         * before the heartbeat so a new start is first polled one loop (about 10 ms) later. */
        bmp_poll(&s_bmp, &s_page1);

        /* 3) Heartbeat: every APP_HEARTBEAT_PERIOD_MS, toggle the LED, log, read the MPU-6500, start a BMP280
         * measurement, refresh the LCD. The BMP280 values on the LCD come from the previous heartbeat. */
        loops++;
        if (loops >= HEARTBEAT_LOOPS) {
            loops = 0U;
            if (mpu_ok) {
                s_page1.mpu_state = mpu_sample(&s_mpu, mpu_calibrated);
            }
            bmp_start(&s_bmp, &s_page1);

            int64_t lcd_us = 0; /* Duration of this refresh; 0 without a working LCD. */
            if (lcd_ok) {
                const int64_t lcd_start_us = esp_timer_get_time();
                lcd_ok = lcd_show_page1(&s_lcd, &s_page1);
                lcd_us = esp_timer_get_time() - lcd_start_us;
            }
            if (led_ok) {
                led_on = !led_on;
                const esp_err_t err = app_led_set(led_on);
                if (err != ESP_OK) {
                    // cppcheck-suppress [misra-c2012-10.1, misra-c2012-10.4] ; Deviation DEV-002: ESP-IDF log macro
                    ESP_LOGW(TAG, "led: set failed (err=%s/0x%x)", esp_err_to_name(err), (unsigned)err);
                }
            }

            const int64_t uptime_ms = esp_timer_get_time() / 1000;
            /* Minimum free stack of this task since boot, in bytes on ESP-IDF (StackType_t is uint8_t).
             * Logged with the heartbeat so the stack size can be verified (coding standard M5). */
            const uint32_t stack_free_min_bytes = (uint32_t)uxTaskGetStackHighWaterMark(NULL);
            // cppcheck-suppress [misra-c2012-10.1, misra-c2012-10.4] ; Deviation DEV-002: ESP-IDF log macro
            ESP_LOGI(TAG,
                     "alive: count=%" PRIu32 " uptime_ms=%" PRId64 " led=%s stack_free_min_bytes=%" PRIu32
                     " lcd_us=%" PRId64,
                     count, uptime_ms, led_ok ? (led_on ? "on" : "off") : "n/a", stack_free_min_bytes, lcd_us);
            count++;
        }

        vTaskDelayUntil(&last_wake, loop_ticks);
    }
}
