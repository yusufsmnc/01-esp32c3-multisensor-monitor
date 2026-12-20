# Coding Standard Deviations

Intentional departures from [`coding-standard.md`](coding-standard.md) are recorded here, as done in
MISRA compliance processes. A deviation is only acceptable when following the rule would be impossible
or would make the code less safe or less clear, and the risk is understood and contained.

**Not recorded here:** findings in vendor code (ESP-IDF, STM32 HAL/LL, CMSIS, FreeRTOS kernel), which is
out of scope.

## How to add a deviation

1. Give it the next ID (`DEV-NNN`).
2. Reference the rule (project rule ID and MISRA/CERT reference).
3. Point to the exact location (file and function, or "project-wide").
4. Explain why the rule cannot or should not be followed here.
5. Describe how the risk is mitigated (test, review, runtime check).
6. Mark the code with a comment: `/* Deviation DEV-NNN: <short reason> */`.
7. If a Cppcheck suppression is needed, suppress only that line and reference the deviation ID.

## Deviation log

| ID | Rule | Location | Reason | Mitigation | Status | Date |
|---|---|---|---|---|---|---|
| DEV-001 | MISRA Rule 8.4 | `main/main.c`: `app_main()` | `app_main` is the application entry point required by ESP-IDF: the framework startup code calls it by name and declares it in no public header, so no prior declaration is visible. A local prototype would only silence the rule (and conflict with Rule 8.5). | Signature `void app_main(void)` is fixed by ESP-IDF; no project code calls it. Suppressed on that line only. | Accepted | 2026-11-28 |
| DEV-002 | T3, T4 / MISRA Rules 10.1, 10.4 | Every `ESP_LOGx` call in project code | Reported at the call site but caused inside the ESP-IDF v6.1.1 log macros: `ESP_LOG_GET_LEVEL(config)` = `(config) & ESP_LOG_LEVEL_MASK` with a signed mask `(1 << ESP_LOG_LEVEL_LEN) - 1` (`esp_log_level.h`), `LOG_LOCAL_LEVEL >= ESP_LOG_GET_LEVEL(...)` (enum vs. signed operands, Rule 10.4) and `(configs) \| ESP_LOG_CONFIGS_DEFAULT` (`esp_log.h`). Vendor code, cannot be changed in the project. | Suppressed per line (`// cppcheck-suppress [misra-c2012-10.1, misra-c2012-10.4]`), never project-wide, so both rules stay active for project expressions (drivers, bit masks). Re-check when ESP-IDF is upgraded. | Accepted | 2026-11-28 |
| DEV-003 | M1 / MISRA Rule 21.3 | `main/app_i2c.c`: `app_i2c_init()` (ESP-IDF `i2c_new_master_bus()`); `components/bmp280/bmp280.c`: `bmp280_init()`, `components/mpu6500/mpu6500.c`: `mpu6500_init()` (ESP-IDF `i2c_master_bus_add_device()`) | The ESP-IDF v6.1.1 I²C master driver allocates its bus object with `heap_caps_calloc()` and an interrupt with `esp_intr_alloc_intrstatus()` inside `i2c_new_master_bus()` (`esp_driver_i2c/i2c_master.c`). There is no static-allocation variant of this API; project code calls no allocator itself. | Called once at boot, before the main loop; the bus is never deleted. `i2c_master_probe()` (the only call after init) does not allocate (checked in `i2c_master.c`). An allocation failure returns an error that is logged, and the system keeps running without I²C. `i2c_master_bus_add_device()` allocates the device object and a list entry (`heap_caps_calloc()`, `i2c_master.c`); `bmp280_init()` and `mpu6500_init()` each call it once at boot and free it with `i2c_master_bus_rm_device()` only on an init error. `i2c_master_transmit_receive()` (register reads) and `i2c_master_transmit()` (register writes, every second since the BMP280 forced measurement) do not allocate (checked in `i2c_master.c`: the only `heap_caps_calloc()` calls are in bus and device creation). Re-check when ESP-IDF is upgraded and when sensor devices are added. | Accepted | 2026-11-29, extended 2026-12-02 and 2026-12-12 |
| DEV-004 | S1, F5 (Required) / MISRA Dir 4.1 | `main/main.c`: `app_bmp_t`, `bmp_start()`, `bmp_poll()`; since 2026-12-13 also `mpu_sample()` (F5 only) | The BMP280 measurement cycle keeps its state in two flags (`ok`, `pending`) instead of an explicit FSM (S1), and a failure has no bounded retry → degraded step (F5): a failed measurement is dropped and the next heartbeat starts a new one, so a missing sensor logs one warning per second. The system-mode state machine (INIT / OPERATIONAL / DEGRADED / FAULT) is the planned Step 8; building a partial one now would be replaced there. Found by independent review R-04/R-05 (`docs/reviews/2026-12-02-bmp280-raw-read.md`). `mpu_sample()` handles a failed MPU-6500 read the same way: one warning per heartbeat, next read one second later (`docs/reviews/2026-12-13-mpu6500-raw-read.md`, R-01). If the sensor lost its settings (SRS-MPU-011), every later read fails until an ESP32 reset, with two warnings per second (driver and application). | Every failure is bounded (I2C timeout 50 ms per transfer, read timeout 30 ms) and logged with its error code; the main loop and heartbeat keep running (disconnect tested on board 2026-12-02). Temporary: closed by Step 8. | Accepted (temporary) | 2026-12-02, extended 2026-12-13 and 2026-12-20 |
| DEV-005 | F3 (Required) / MISRA Dir 4.11 | `components/mpu6500/mpu6500_convert.c`: `mpu6500_decode()`, `mpu6500_to_units()`, `mpu6500_gyro_to_counts()` | The helpers are visible to applications because `mpu6500.h` includes their header for the data types, but they do not check for NULL. They are the internal, pure-C part of the driver; a check there would repeat the one in the driver API. Found by independent review R-03 (`docs/reviews/2026-12-13-mpu6500-unit-conversion.md`). | The only firmware callers, `mpu6500_read_raw()`, `mpu6500_convert()` and `mpu6500_calibrate_gyro()` (through `mpu6500_calib.c`), check every pointer first; the checks of the last two are unit-tested. The header states "must not be NULL" for each parameter. | Accepted | 2026-12-13 |

<!--
Example:
| DEV-001 | M1 / MISRA Rule 21.3 | Project-wide (ESP-IDF framework) | ESP-IDF APIs allocate internally (e.g. driver install, task creation); project code itself does not call malloc. | All allocations happen at init; heap minimum free size is logged and checked against a threshold at runtime. | Accepted | 2026-12-01 |
| DEV-002 | F2 / MISRA Rule 17.7 | main/app_display.c: lcd_update() | Return value of lcd_write() ignored in the 100 ms refresh loop; a missed frame is harmless and is overwritten on the next cycle. | Error counter incremented and reported in status log every 10 s. | Accepted | 2026-12-05 |
-->

## Status values

- **Proposed** — under consideration.
- **Accepted** — deviation approved and in effect.
- **Closed** — code changed, deviation no longer needed (keep the row for history).
