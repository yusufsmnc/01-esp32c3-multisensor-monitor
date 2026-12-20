# Software Requirements Specification (SRS)

Project: ESP32-C3 multi-sensor monitor (Level 1) · Document status: draft, covers Step 5 (BMP280) and Step 6 (MPU-6500), both implemented.

## 1. Purpose and scope

This document lists what the firmware **shall** do, how each requirement is verified, and where it is implemented.
It is written after the code for Steps 0–5, so it records the behaviour as built and makes the verification gaps
visible. New features get their requirements here **before** they are implemented.

| Area | Prefix | Status in this revision |
|---|---|---|
| BMP280 driver (`components/bmp280/`) | `SRS-BMP` | Section 3 |
| MPU-6500 driver (`components/mpu6500/`) | `SRS-MPU` | Section 3a (implementation in progress) |
| Application integration (`main/`) | `SRS-APP` | Section 4 (BMP280 and MPU-6500) |
| Non-functional | `SRS-NFR` | Section 5 |
| GPIO (LED, button), log format, I²C bus scan (Steps 2–4) | `SRS-GPIO`, `SRS-LOG`, `SRS-I2C` | Not written yet (planned) |
| LCD, system modes (Steps 7–8) | — | Written before implementation |

## 2. Conventions

- **ID:** `SRS-<area>-NNN`. IDs are never reused or renumbered; a dropped requirement stays in the table as
  *Withdrawn*, so old test reports and commit messages keep pointing at the right text.
- **Wording:** "shall" = mandatory. One requirement states one verifiable behaviour.
- **Verification methods (IADT):**
  **T** test (automated: QEMU + Unity, `test/`), **D** demonstration (on the board, log evidence),
  **A** analysis (worst-case range or overflow analysis, documented in an ADR or source comment),
  **I** inspection (code review against the requirement).
- **Status:**
  **Verified** = every branch of the requirement has T or D evidence (A where a test is impossible);
  **Partial** = some branches have T/D evidence, the rest inspection only;
  **Inspection only** = no test or board evidence yet;
  **Planned** = not implemented yet; the Evidence column then describes the planned verification.
- **Evidence:** QEMU tests are named by their function in
  `test/bmp280_compensate_qemu/main/test_bmp280_compensate.c` (all 9 pass, 2026-12-03),
  `test/bmp280_driver_qemu/main/test_bmp280_driver.c` (simulated I²C bus, ADR-024; all 16 pass, 2026-12-20)
  and `test/mpu6500_convert_qemu/main/` (`test_mpu6500_convert.c`, `test_mpu6500_calib.c`; all 22 pass, 2026-12-13). Board evidence is the
  matching row of the README "Test results" table, with its date.
- **Traceability tags:** a comment line `Implements: SRS-xxx-NNN` at each implementing function (in the file header
  for requirements that apply to a whole file) and `Verifies: SRS-xxx-NNN` at each automated test. Several IDs are
  separated by commas on the same line. The tags follow the "Implemented in" column and the T evidence below; list
  them with `git grep -nE "(Implements|Verifies): SRS-" -- main components test`. A tag shows where a requirement is
  handled, not that it is verified: only the Status column says that.
- **References:** Bosch BMP280 datasheet BST-BMP280-DS001 rev. 1.26 ("DS"), InvenSense MPU-6500
  Product Specification PS-MPU-6500A rev. 1.1 ("PS") and Register Map RM-MPU-6500A rev. 2.1 ("RM"), ADRs in `docs/adr/`,
  deviations in [deviations.md](deviations.md).

## 3. BMP280 driver (`components/bmp280/`)

| ID | Requirement | Implemented in | Method | Evidence | Status |
|---|---|---|---|---|---|
| SRS-BMP-001 | `bmp280_init()` shall read the chip ID register (0xD0) and accept only 0x58 (BMP280). Any other value shall return `ESP_ERR_NOT_SUPPORTED`; 0x60 (BME280) shall be logged as such. | `bmp280_init()` | T, D | D: `init: chip_id=0x58 addr=0x76` (2026-12-02). Other IDs: no BME280 or other part available. T: `test_init_rejects_other_chip_ids` (0x60, 0x00, 0xFF), `test_init_logs_bme280_by_name` (log text) | Verified |
| SRS-BMP-002 | `bmp280_init()` shall read the calibration block 0x88–0x9F in one burst and decode it LSB first (DS 3.11.2). If `dig_T1` or `dig_P1` is 0, it shall return `ESP_ERR_INVALID_RESPONSE`. | `read_calib()`, `le_u16()`, `le_s16()` | T, D | D: `calib t1=28500 … p9=6000`, signed values decoded with correct sign, layout checked against DS table 17 (2026-12-02); confirmed by the compensation cross-check (SRS-BMP-010). T: `test_init_reads_calibration_and_writes_settings`, `test_init_rejects_zero_calibration` | Verified |
| SRS-BMP-003 | `bmp280_init()` shall write `ctrl_meas` = 0x24 (temperature x1, pressure x1, sleep) **before** `config` = 0x00 (filter off), read both back, and return `ESP_ERR_INVALID_RESPONSE` on a mismatch (ADR-013). | `configure()` | T, D | D: `configured ctrl_meas=0x24 config=0x00 mode=sleep` (2026-12-02), also after a reset with the sensor left in normal mode (0x27 / 0xC0). T: order of the writes `test_init_reads_calibration_and_writes_settings`, mismatch of each register `test_init_rejects_settings_readback_mismatch` | Verified |
| SRS-BMP-004 | On any `bmp280_init()` error, the driver shall remove the device from the bus and leave no usable handle (`dev == NULL`), also if the instance held an old handle before the call. If ESP-IDF rejects the removal, the driver shall log it and return the first error; the device then stays attached. | `bmp280_init()` | T, D | D: SDA removed → `init: chip id read failed … (err=ESP_ERR_INVALID_RESPONSE/0x108)`, device removed (2026-12-02). T: `test_init_passes_on_error_of_every_transfer` (all 5 transfers), `test_init_add_device_failure`, `test_init_keeps_first_error_when_remove_fails`, `test_init_succeeds_after_failed_init`, `test_null_arguments_are_rejected` and the three `test_init_rejects_…` tests; every test starts with garbage in the instance | Verified |
| SRS-BMP-005 | Every function of the driver API (`bmp280.h`) shall return `ESP_ERR_INVALID_ARG` for a NULL pointer, and every function after init shall return `ESP_ERR_INVALID_STATE` when the sensor is not initialised. | all functions in `bmp280.h` | T | T: `test_null_arguments_are_rejected`, `test_calls_without_init_are_rejected` | Verified |
| SRS-BMP-006 | Every I²C transfer shall be bounded by the caller's `timeout_ms`. | `read_regs()`, `write_reg()` | T, I | T: `check_bus_use()` in `test_bmp280_driver.c` checks after every test, and before every reset inside a test, that each transfer got the caller's `timeout_ms`. Not tested: that a transfer really ends in time; the stuck-bus (SDA to GND) test was done for the bus scan only (Step 4), not for the driver | Partial |
| SRS-BMP-007 | `bmp280_start_measurement()` shall start one forced-mode measurement by writing `ctrl_meas` = 0x25 (oversampling fields included) and return without waiting for the conversion. | `bmp280_start_measurement()` | T, D, I | D: first read ~11 ms after the start already finds the result, `tries=1` in every sample (2026-12-02). T: `test_start_writes_forced_mode_once` (one write of 0x25, no further transfer) | Verified |
| SRS-BMP-008 | `bmp280_read_raw()` shall return `ESP_ERR_NOT_FINISHED` until `ctrl_meas` mode = sleep and `status.measuring` = 0, then read 0xF7–0xFC in one burst so both values come from the same conversion (DS 3.9). | `bmp280_read_raw()` | T, D | D: completion path, 8/8 samples (2026-12-02). T: `test_read_raw_waits_for_sleep_and_not_measuring` (also that the data is read in one transfer), `test_read_raw_passes_on_bus_errors`. `ESP_ERR_NOT_FINISHED` was never observed on the board | Verified |
| SRS-BMP-009 | `bmp280_read_raw()` shall return `ESP_ERR_INVALID_RESPONSE` if the oversampling fields of `ctrl_meas` no longer hold x1/x1 (sensor reset or bus fault). | `bmp280_read_raw()` | T | T: `test_read_raw_detects_lost_settings` (simulated register values). Sensor power loss on the board (VCC disconnect) not tried | Verified |
| SRS-BMP-010 | Temperature compensation shall implement DS 3.11.3 in integer arithmetic with result in 0.01 °C, without signed overflow for any 20-bit raw value and any 16-bit calibration (ADR-015). | `bmp280_comp_temperature()` | T, D, A | T: `test_board_sample_matches_datasheet_integer_reference`, `test_temperature_raw_range_ends_match_reference`, `test_temperature_worst_case_calibration_does_not_overflow`. D: 18/18 samples match the DS floating-point formula within 0.0039 °C (`pc_tools/bmp280_crosscheck.py`, 2026-12-03). A: range comments in the source | Verified |
| SRS-BMP-011 | Pressure compensation shall implement DS 3.11.3 in 64-bit integer arithmetic with result in Pa, unsigned Q24.8, without signed overflow. A zero divisor, a product that would overflow, or a negative result shall give 0, which `bmp280_compensate()` returns as `ESP_ERR_INVALID_RESPONSE` (ADR-017). | `bmp280_comp_pressure()`, `bmp280_compensate()` | T, D, A | T: `test_board_sample_matches_datasheet_integer_reference` (pressure assertion), `test_pressure_raw_min_matches_reference`, `test_pressure_negative_result_returns_zero`, `test_pressure_zero_divisor_returns_zero`, `test_pressure_guard_p1_product_overflow_returns_zero`, `test_pressure_guard_numerator_overflow_returns_zero`, `test_pressure_guard_quotient_limit_returns_zero`. D: 18/18 within 0.86 Pa (2026-12-03). A: ADR-017, `_Static_assert` on the result bound. Error mapping: `test_compensate_maps_invalid_pressure_to_error` | Verified |
| SRS-BMP-012 | The driver shall take bus, address, clock and timeout from the caller (`bmp280_config_t`) and shall not depend on `app_config.h` (ADR-012). | `bmp280.h` | T, I | T: address, clock and timeout in `test_init_reads_calibration_and_writes_settings`. I: `REQUIRES esp_driver_i2c` only; the QEMU test apps build the component without the firmware's `main/` | Verified |

## 3a. MPU-6500 driver (`components/mpu6500/`)

The module is labelled MPU-6050 but carries an MPU-6500 (found by the identity check, ADR-019). Written before the
implementation (Step 6). The long-term goal is continuous motion data
(rocket-style telemetry prototype, Level 2), so the ranges are configurable and the gyro zero offset is calibrated. Step 6
itself reads once per second. Bench profile: ±8 g / ±1000 °/s; the wider profile ±16 g / ±2000 °/s is selectable.

| ID | Requirement | Implemented in | Method | Evidence | Status |
|---|---|---|---|---|---|
| SRS-MPU-001 | `mpu6500_init()` shall read WHO_AM_I (0x75) and accept only 0x70 (RM 4.38). Any other value, including 0x68 (MPU-6050), shall be logged and return `ESP_ERR_NOT_SUPPORTED`. | `check_identity()` | D, I | D: `init: who_am_i=0x70 addr=0x68` (2026-12-12). Reject path: only seen with the first version, which expected 0x68 (`unknown who_am_i=0x70 … (err=ESP_ERR_NOT_SUPPORTED/0x106)`) | Partial |
| SRS-MPU-002 | `mpu6500_init()` shall write `PWR_MGMT_1` (0x6B) = 0x01: awake, best available clock source (RM 4.34), and `PWR_MGMT_2` (0x6C) = 0x00: all axes on (RM 4.35). These are also the reset values, but an earlier firmware can have left others. | `configure()` | D, I | D: `init: readback pwr_mgmt_1=0x01 pwr_mgmt_2=0x00 … match=1` (2026-12-12). Both values are also the reset values, so this does not show the write itself: starting from other values is not tested, the write is checked by inspection | Partial |
| SRS-MPU-003 | `mpu6500_init()` shall write `SMPLRT_DIV` (0x19) = 0x09 (100 Hz), `CONFIG` (0x1A) = 0x03 (gyro low-pass 41 Hz), `ACCEL_CONFIG2` (0x1D) = 0x03 (accel low-pass 41 Hz, a separate register on this part), and `GYRO_CONFIG` (0x1B) and `ACCEL_CONFIG` (0x1C) for the ranges chosen by the caller (±250/500/1000/2000 °/s, ±2/4/8/16 g; any other value returns `ESP_ERR_INVALID_ARG`), without relying on reset values: an ESP32 reset does not reset the sensor. | `build_settings()`, `configure()` | D, I | D: ±8 g / ±1000 °/s → `smplrt_div=0x09 config=0x03 gyro_config=0x10 accel_config=0x10 accel_config2=0x03 match=1`, written over the settings of a previous build (±16 g / ±2000 °/s, `0x18`/`0x18`) without a power cycle (2026-12-12). The other ranges and the rejection of an unknown range: inspection only | Partial |
| SRS-MPU-004 | `mpu6500_init()` shall read back every register written by SRS-MPU-002 and SRS-MPU-003 and return `ESP_ERR_INVALID_RESPONSE` on a mismatch. | `configure()`, `settings_match()` | D, I | D: matching case, two profiles (2026-12-12). Mismatch: inspection only | Partial |
| SRS-MPU-005 | On any `mpu6500_init()` error the sensor shall be left detached: device removed from the bus and no usable handle. | `mpu6500_init()` | D, I | D: SDA removed at boot → `init: who_am_i read failed … (err=ESP_ERR_INVALID_RESPONSE/0x108)` (2026-12-12, build before the rename to `mpu6500`, same code path). Other error points: inspection only | Partial |
| SRS-MPU-006 | Every function of the driver API (`mpu6500.h`) shall return `ESP_ERR_INVALID_ARG` for a NULL pointer, and every function that needs an initialised sensor shall return `ESP_ERR_INVALID_STATE` without one. | `mpu6500_init()`, `mpu6500_read_raw()`, `mpu6500_calibrate_gyro()`, `mpu6500_convert()` | T, I | T: `mpu6500_convert()` and `mpu6500_calibrate_gyro()`: each NULL argument, sensor not initialised; `mpu6500_convert()`: invalid stored range, `test/mpu6500_convert_qemu/` (2026-12-13). `mpu6500_init()` and `mpu6500_read_raw()`: inspection only. The pure-C helpers in `mpu6500_convert.h` are not part of the API (DEV-005) | Partial |
| SRS-MPU-007 | Every I²C transfer shall be bounded by the caller's `timeout_ms`. | `read_regs()`, `write_reg()` | D, I | SDA shorted to GND: not tested with this driver. ESP-IDF bounds the bus clear of a stuck bus with its own 50 ms limit, in addition to `timeout_ms` | Inspection only |
| SRS-MPU-008 | Acceleration and angular rate of one sample shall be read in one burst 0x3B–0x48, so that all axes belong together. The temperature bytes 0x41–0x42 are discarded. | `mpu6500_read_raw()`, `mpu6500_decode()` | I | Inspection; bus capture if a logic analyser is available. Open point: the MPU-6050 register map guarantees one sampling instant per burst, the MPU-6500 documents do not state it | Inspection only |
| SRS-MPU-009 | Raw values shall be decoded MSB first as 16-bit two's complement (RM 4.22, 4.24, PS 3.1, 3.2). | `mpu6500_decode()` | T, D | D: board turned over: `accel_z` 4010…4042 → -4169 (2026-12-13). T: 0x0000, 0x7FFF, 0x8000, 0xFFFF and byte order, `test/mpu6500_convert_qemu/` (2026-12-13) | Verified |
| SRS-MPU-010 | Raw values shall be converted in integer arithmetic to mg and 0.01 °/s with the sensitivity of the configured range (PS 3.1, 3.2), rounded to the nearest unit, without overflow for any 16-bit input. | `mpu6500_to_units()`, `mpu6500_convert()` | T, A | T: all 16 combinations of the two ranges; `mpu6500_convert()` uses the ranges stored in the instance; range ends, zero and rounding cases for every range against exact fractions computed in Python; all 65 536 inputs in every range checked to be at most half a unit off, `test/mpu6500_convert_qemu/` (2026-12-13). A: largest product 32768 × 1000 plus half a divisor is below `INT32_MAX` (comment in `scale_rounded()`) | Verified |
| SRS-MPU-011 | The read function shall return `ESP_ERR_INVALID_RESPONSE` if the settings block 0x19–0x1D no longer holds the values written at init. A sensor that lost power restarts awake with these registers at 0x00 (RM 3), so it would otherwise deliver plausible data in the wrong range and with wider filters (250 Hz / 460 Hz instead of 41 Hz, RM 4.5, 4.8). `PWR_MGMT_1` cannot show this: its reset value equals the configured one. The settings are read after the data, so that a power loss between the two transfers is detected too. The driver only reports the loss; recovery belongs to Step 8. | `check_settings()`, `settings_match()`, `mpu6500_read_raw()` | D, I | D: 3V3 wire of the sensor removed and restored while running → 30 of 30 logged reads rejected, `read: settings lost smplrt_div=0x00 … accel_config2=0x00 (err=ESP_ERR_INVALID_RESPONSE/0x108)`; after a reset `match=1` and samples again (2026-12-20). Power loss between the two transfers: inspection only | Partial |
| SRS-MPU-012 | The driver shall take bus, address, clock and timeout from the caller and shall not depend on `app_config.h` (ADR-012). | `mpu6500.h` | I | `REQUIRES esp_driver_i2c` only. The component also builds without `main/`, in the test app `test/mpu6500_convert_qemu/` | Inspection only |
| SRS-MPU-013 | The driver shall provide a gyro zero calibration that averages a caller-defined number of samples per axis and stores the result as the offset. It is called with the sensor at rest. | `mpu6500_calibrate_gyro()`, `mpu6500_calib.c` | T, D | T: averages with given samples, rounding, 70 000 samples at the range ends, `test/mpu6500_convert_qemu/` (2026-12-13). D: `calib: done offset_x=-101 offset_y=270 offset_z=-10`; 4 boots after a reset agree within 2 counts (2026-12-13) | Verified |
| SRS-MPU-014 | The calibration shall be rejected with an error, leaving the stored offsets unchanged, if on any axis the spread (max - min) of the samples or the absolute average exceeds its limit. A slow constant rotation within the average limit cannot be told apart from an offset. | `mpu6500_gyro_calib_finish()`, `mpu6500_gyro_to_counts()`, `mpu6500_calibrate_gyro()` | T, D | T: each limit at and just above its value on every axis, both signs; a rejected result leaves the offsets unchanged (2026-12-13). D: board moved by hand: `min_y=-7251 max_y=5706` → `calib: rejected … (err=ESP_FAIL/0xffffffff)` (2026-12-13) | Verified |
| SRS-MPU-015 | Reported angular rates shall have the stored offset subtracted, without overflow. Before a successful calibration the offset is 0. | `mpu6500_to_units()`, `mpu6500_convert()`, `mpu6500_init()` | T, D | T: subtraction per axis; range ends with the largest offset of the opposite sign (2026-12-13). D: at rest every sample within ±0.12 °/s after the calibration, before it Y read 8.2 °/s (22 samples, 2026-12-13) | Verified |
| SRS-MPU-016 | `mpu6500_init()` shall write 0x00 to `USER_CTRL` (0x6A), `FIFO_EN` (0x23) and the gyroscope offset registers (0x13–0x18) (RM 4.33, 4.11, 4.3), read them back, and return `ESP_ERR_INVALID_RESPONSE` on a mismatch. | `clear_leftovers()` | D, I | D: a temporary test build left `user_ctrl=0x40 fifo_en=0x08`, gyro offsets `0x0101`; the normal build without a power cycle → `cleared user_ctrl=0x00 fifo_en=0x00 gyro_offset_x=0x0000 … match=1` (2026-12-13). Mismatch: inspection only | Partial |
| SRS-MPU-017 | `mpu6500_init()` shall read and log the accelerometer offset registers (0x77–0x7E) and shall not write them; a failed read is an init error (SRS-MPU-005). They hold values that survive a power cycle, probably factory values (ADR-021). | `log_accel_offsets()` | D, I | D: `init: accel offset registers x=0x110e y=0x15e4 z=0x223c`, identical before and after a power cycle (2026-12-13). I: no write to 0x77–0x7E | Verified |

## 4. Application integration (`main/`)

| ID | Requirement | Implemented in | Method | Evidence | Status |
|---|---|---|---|---|---|
| SRS-APP-001 | The application shall start one BMP280 forced measurement per heartbeat (`APP_HEARTBEAT_PERIOD_MS`, 1 s) unless the previous one is still pending. | `bmp_start()`, `app_main()` | D, I | D: one sample per second in the log (2026-12-02/03). The sample period has not been measured (Step 10) | Partial |
| SRS-APP-002 | The application shall poll a pending measurement every main-loop cycle (10 ms) and abandon it once `APP_BMP280_READ_TIMEOUT_US` (30 ms) have passed since the start, logging a warning with `tries` and `wait_us`. | `bmp_poll()` | I | Timeout path not tested (README "Known issues") | Inspection only |
| SRS-APP-003 | A BMP280 init failure or a measurement error shall not stop the main loop; the heartbeat shall continue. | `app_main()`, `bmp_start()`, `bmp_poll()` | D | D: SDA removed at boot and while running → error logged, heartbeat continues, samples resume after reconnect without re-init (2026-12-02) | Verified |
| SRS-APP-004 | Each successful measurement shall be logged as integers: `temp_centi_c`, `press_pa`, `adc_t`, `adc_p`, `tries`, `wait_us`. | `bmp_poll()` | D | D: `sample temp_centi_c=2393 press_pa=89304 adc_t=532592 adc_p=397264 …` (2026-12-03); the cross-check tool parses this line | Verified |
| SRS-APP-005 | The application shall not start an I²C transfer to the MPU-6500, including the bus scan, earlier than 100 ms after `esp_timer` starts. The sensor needs up to 100 ms after power-up for register access (PS 3.3), and `esp_timer` starts after power-up, so the wait is conservative. | `wait_sensor_power_up()` | D | D: scan 120 ms after `i2c: init` following a reset (2026-12-12). 3 cold starts (USB unplugged and replugged): the sensor was initialised and delivered calibrated samples each time; the boot log itself was not captured (2026-12-13) | Verified |
| SRS-APP-006 | The application shall read the MPU-6500 once per heartbeat and log the result as integers: acceleration in mg and angular rate in 0.01 °/s for X, Y and Z. | `mpu_sample()`, `app_main()` | D | D: board turned by hand: the vertical axis reads -993…-1016 mg (X), -994 mg (Y), -1041…966 mg (Z); 84/84 logged values match the raw counts recomputed in Python (`pc_tools/mpu6500_crosscheck.py`, 2026-12-13) | Verified |
| SRS-APP-007 | An MPU-6500 init or read failure shall stop neither the main loop nor the BMP280 measurements, and a BMP280 failure shall not stop the MPU-6500 readings. | `app_main()` , `mpu_sample()` | D | D: MPU-6500 SDA removed at boot → error logged, heartbeat and BMP280 samples continue (2026-12-12, build before the rename). MPU-6500 SDA removed while running → `read failed` once per second, BMP280 samples continue, readings resume after reconnecting (2026-12-13). BMP280 failure: not tested yet | Partial |
| SRS-APP-008 | The application shall run the gyro calibration at boot and repeat a failed one, at most 5 attempts in total. If none succeeds, the application shall log a warning, continue with offset 0, and show in every MPU-6500 sample line whether the data is calibrated. | `mpu_calibrate()`, `app_main()`, `mpu_sample()` | D | D: boot at rest → `calibrated=1`; board moved → rejected, `calibrated=0`, loop continues (2026-12-13). Board moved for 8 s → 5 rejected attempts, `not calibrated attempts=5`, then normal operation (2026-12-13). Board moved, then put down: 4 rejected attempts, the 5th succeeds, `calibrated=1` (2026-12-13). SDA removed during the 2nd attempt → `calib: read failed samples=79`, 3 more attempts fail within 0.2 s, `not calibrated attempts=5 (err=ESP_ERR_INVALID_RESPONSE/0x108)`, samples return with `calibrated=0` after reconnecting (2026-12-13). 3 cold starts (USB unplugged and replugged): `calibrated=1` each time; the time of the first heartbeat shows that 3, 4 and 3 attempts were needed (2026-12-13) | Verified |

Known limitation: a failed measurement is dropped without retry or re-init, and there is no DEGRADED mode yet
(deviation DEV-004, closed by Step 8).

## 5. Non-functional requirements

| ID | Requirement | Implemented in | Method | Evidence | Status |
|---|---|---|---|---|---|
| SRS-NFR-001 | The measurement path (driver, compensation, logging) shall use no floating-point arithmetic. The ESP32-C3 has no FPU. | `components/bmp280/`, `components/mpu6500/`, `main/main.c` | I, A | `-Wdouble-promotion` in `main`, `bmp280`, `mpu6500` and the test apps; CI fails on any warning in project code | Verified |
| SRS-NFR-002 | Project code shall not allocate heap memory after init. The ESP-IDF I²C allocations at boot are the only exception (deviation DEV-003). | `components/bmp280/`, `components/mpu6500/`, `main/` | I | DEV-003 review of `i2c_master.c`: register transfers do not allocate | Verified |

## 6. Verification summary

| Status | Count | IDs |
|---|---|---|
| Verified | 24 | BMP-001 to BMP-005, BMP-007 to BMP-012, MPU-009, MPU-010, MPU-013 to MPU-015, MPU-017, APP-003 to APP-006, APP-008, NFR-001, NFR-002 |
| Partial | 11 | BMP-006, MPU-001 to MPU-006, MPU-011, MPU-016, APP-001, APP-007 |
| Inspection only | 4 | MPU-007, MPU-008, MPU-012, APP-002 |
| Planned | 0 | — |

Planned to close the gaps: the MPU-6500 driver error paths get tests on the same simulated I²C bus as the BMP280
(ADR-024). The timeout and stuck-bus paths (BMP-006, APP-002) are board tests for Step 8 (sensor disconnect scenario);
the sensor power loss behind BMP-009 is repeated there on the board.

## 7. Revision history

| Date | Change |
|---|---|
| 2026-12-03 | First draft: BMP280 driver, its application integration, two non-functional requirements. |
| 2026-12-12 | Traceability tags added to code and tests; the board sample test added to the evidence of SRS-BMP-011. No requirement or status changed. |
| 2026-12-12 | MPU-6050 requirements (SRS-MPU-001…015, SRS-APP-005…008) added before the implementation; status *Planned* introduced. |
| 2026-12-12 | The sensor is an MPU-6500 (ADR-019): SRS-MPU-001, 002, 003, 008 and 011 changed, references changed, the area prefix stays `SRS-MPU`. First evidence for SRS-MPU-001, SRS-MPU-005 and SRS-APP-007. |
| 2026-12-12 | SRS-MPU-002 extended by `PWR_MGMT_2`: an axis switched off by an earlier firmware would stay off. SRS-MPU-002 to SRS-MPU-004: Planned → Partial with the first board evidence; inspection added as method of 002 and 003. |
| 2026-12-13 | SRS-MPU-016 and SRS-MPU-017 added (ADR-021): registers left by an earlier firmware. First board evidence: 016 Partial, 017 Verified. |
| 2026-12-13 | Raw readout: SRS-MPU-008 Planned → Inspection only, SRS-MPU-009 Planned → Partial, evidence for SRS-APP-007 extended. |
| 2026-12-13 | Unit conversion: SRS-MPU-010 Planned → Verified and SRS-MPU-009 Partial → Verified by QEMU tests, SRS-APP-006 Planned → Verified on the board. |
| 2026-12-13 | Independent review of the unit conversion: SRS-MPU-006 limited to the driver API (DEV-005) and Inspection only → Partial by QEMU tests of `mpu6500_convert()`; more tests for SRS-MPU-010. |
| 2026-12-13 | Gyroscope calibration: SRS-MPU-013 to SRS-MPU-015 Planned → Verified by QEMU tests and on the board. SRS-APP-008 changed: a failed calibration is repeated, Planned → Verified. SRS-APP-005 Partial → Verified by 3 cold starts. |
| 2026-12-20 | Power loss of the MPU-6500: SRS-MPU-011 Planned → Partial by a board test, order of the two transfers and the limit to error reporting added. |
| 2026-12-20 | BMP280 driver tests on a simulated I²C bus (ADR-024): SRS-BMP-001, 002, 004, 005, 008, 009 and 011 → Verified, SRS-BMP-006 Inspection only → Partial. SRS-BMP-005 limited to the driver API in `bmp280.h`, as SRS-MPU-006; the pure calculation functions in `bmp280_compensate.h` do not check for NULL. SRS-BMP-004 states the exception of a rejected removal (independent review R-02). |
