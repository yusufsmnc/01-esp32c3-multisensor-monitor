# Software Requirements Specification (SRS)

Project: ESP32-C3 multi-sensor monitor (Level 1) · Document status: draft, covers Step 5 (BMP280, implemented) and Step 6 (MPU-6050, planned).

## 1. Purpose and scope

This document lists what the firmware **shall** do, how each requirement is verified, and where it is implemented.
It is written after the code for Steps 0–5, so it records the behaviour as built and makes the verification gaps
visible. New features get their requirements here **before** they are implemented.

| Area | Prefix | Status in this revision |
|---|---|---|
| BMP280 driver (`components/bmp280/`) | `SRS-BMP` | Section 3 |
| MPU-6050 driver (`components/mpu6050/`) | `SRS-MPU` | Section 3a (requirements only, not implemented yet) |
| Application integration (`main/`) | `SRS-APP` | Section 4 (BMP280 and MPU-6050) |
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
  `test/bmp280_compensate_qemu/main/test_bmp280_compensate.c` (all 9 pass, 2026-12-03). Board evidence is the
  matching row of the README "Test results" table, with its date.
- **Traceability tags:** a comment line `Implements: SRS-xxx-NNN` at each implementing function (in the file header
  for requirements that apply to a whole file) and `Verifies: SRS-xxx-NNN` at each automated test. Several IDs are
  separated by commas on the same line. The tags follow the "Implemented in" column and the T evidence below; list
  them with `git grep -nE "(Implements|Verifies): SRS-" -- main components test`. A tag shows where a requirement is
  handled, not that it is verified: only the Status column says that.
- **References:** Bosch BMP280 datasheet BST-BMP280-DS001 rev. 1.26 ("DS"), InvenSense MPU-6000/MPU-6050
  Product Specification PS-MPU-6000A rev. 3.1 ("PS") and Register Map RM-MPU-6000A rev. 4.2 ("RM"), ADRs in `docs/adr/`,
  deviations in [deviations.md](deviations.md).

## 3. BMP280 driver (`components/bmp280/`)

| ID | Requirement | Implemented in | Method | Evidence | Status |
|---|---|---|---|---|---|
| SRS-BMP-001 | `bmp280_init()` shall read the chip ID register (0xD0) and accept only 0x58 (BMP280). Any other value shall return `ESP_ERR_NOT_SUPPORTED`; 0x60 (BME280) shall be logged as such. | `bmp280_init()` | D, I | D: `init: chip_id=0x58 addr=0x76` (2026-12-02). Other IDs: no BME280 or other part available | Partial |
| SRS-BMP-002 | `bmp280_init()` shall read the calibration block 0x88–0x9F in one burst and decode it LSB first (DS 3.11.2). If `dig_T1` or `dig_P1` is 0, it shall return `ESP_ERR_INVALID_RESPONSE`. | `read_calib()`, `le_u16()`, `le_s16()` | D, I | D: `calib t1=28500 … p9=6000`, signed values decoded with correct sign, layout checked against DS table 17 (2026-12-02); confirmed by the compensation cross-check (SRS-BMP-010). Zero path: not tested | Partial |
| SRS-BMP-003 | `bmp280_init()` shall write `ctrl_meas` = 0x24 (temperature x1, pressure x1, sleep) **before** `config` = 0x00 (filter off), read both back, and return `ESP_ERR_INVALID_RESPONSE` on a mismatch (ADR-013). | `configure()` | D | D: `configured ctrl_meas=0x24 config=0x00 mode=sleep` (2026-12-02), also after a reset with the sensor left in normal mode (0x27 / 0xC0) | Verified |
| SRS-BMP-004 | On any `bmp280_init()` error, the sensor shall be left detached: device removed from the bus and no usable handle (`dev == NULL`). | `bmp280_init()` | D, I | D: SDA removed → `init: chip id read failed … (err=ESP_ERR_INVALID_RESPONSE/0x108)`, device removed (2026-12-02). Other error points (calibration, configure): inspection only | Partial |
| SRS-BMP-005 | Every public function shall return `ESP_ERR_INVALID_ARG` for a NULL pointer, and every function after init shall return `ESP_ERR_INVALID_STATE` when the sensor is not initialised. | all public functions | I | — | Inspection only |
| SRS-BMP-006 | Every I²C transfer shall be bounded by the caller's `timeout_ms`. | `read_regs()`, `write_reg()` | I | Stuck-bus (SDA to GND) test done for the bus scan only (Step 4), not for the driver | Inspection only |
| SRS-BMP-007 | `bmp280_start_measurement()` shall start one forced-mode measurement by writing `ctrl_meas` = 0x25 (oversampling fields included) and return without waiting for the conversion. | `bmp280_start_measurement()` | D, I | D: first read ~11 ms after the start already finds the result, `tries=1` in every sample (2026-12-02) | Verified |
| SRS-BMP-008 | `bmp280_read_raw()` shall return `ESP_ERR_NOT_FINISHED` until `ctrl_meas` mode = sleep and `status.measuring` = 0, then read 0xF7–0xFC in one burst so both values come from the same conversion (DS 3.9). | `bmp280_read_raw()` | D, I | D: completion path, 8/8 samples (2026-12-02). `ESP_ERR_NOT_FINISHED` branch: never observed on the board | Partial |
| SRS-BMP-009 | `bmp280_read_raw()` shall return `ESP_ERR_INVALID_RESPONSE` if the oversampling fields of `ctrl_meas` no longer hold x1/x1 (sensor reset or bus fault). | `bmp280_read_raw()` | I | Sensor power loss (VCC disconnect) not tried | Inspection only |
| SRS-BMP-010 | Temperature compensation shall implement DS 3.11.3 in integer arithmetic with result in 0.01 °C, without signed overflow for any 20-bit raw value and any 16-bit calibration (ADR-015). | `bmp280_comp_temperature()` | T, D, A | T: `test_board_sample_matches_datasheet_integer_reference`, `test_temperature_raw_range_ends_match_reference`, `test_temperature_worst_case_calibration_does_not_overflow`. D: 18/18 samples match the DS floating-point formula within 0.0039 °C (`pc_tools/bmp280_crosscheck.py`, 2026-12-03). A: range comments in the source | Verified |
| SRS-BMP-011 | Pressure compensation shall implement DS 3.11.3 in 64-bit integer arithmetic with result in Pa, unsigned Q24.8, without signed overflow. A zero divisor, a product that would overflow, or a negative result shall give 0, which `bmp280_compensate()` returns as `ESP_ERR_INVALID_RESPONSE` (ADR-017). | `bmp280_comp_pressure()`, `bmp280_compensate()` | T, D, A | T: `test_board_sample_matches_datasheet_integer_reference` (pressure assertion), `test_pressure_raw_min_matches_reference`, `test_pressure_negative_result_returns_zero`, `test_pressure_zero_divisor_returns_zero`, `test_pressure_guard_p1_product_overflow_returns_zero`, `test_pressure_guard_numerator_overflow_returns_zero`, `test_pressure_guard_quotient_limit_returns_zero`. D: 18/18 within 0.86 Pa (2026-12-03). A: ADR-017, `_Static_assert` on the result bound. Not tested: the `ESP_ERR_INVALID_RESPONSE` mapping in `bmp280_compensate()` | Partial |
| SRS-BMP-012 | The driver shall take bus, address, clock and timeout from the caller (`bmp280_config_t`) and shall not depend on `app_config.h` (ADR-012). | `bmp280.h` | I | `REQUIRES esp_driver_i2c` only; the QEMU test app builds the component without `main/` | Verified |

## 3a. MPU-6050 driver (`components/mpu6050/`)

Written before the implementation (Step 6). The long-term goal is continuous motion data
(rocket-style telemetry prototype, Level 2), so the ranges are configurable and the gyro zero offset is calibrated. Step 6
itself reads once per second. Bench profile: ±8 g / ±1000 °/s; the wider profile ±16 g / ±2000 °/s is selectable.

| ID | Requirement | Implemented in | Method | Evidence | Status |
|---|---|---|---|---|---|
| SRS-MPU-001 | `mpu6050_init()` shall read WHO_AM_I (0x75) and accept only 0x68 (RM 4.32). Any other value shall be logged and return `ESP_ERR_NOT_SUPPORTED`. | — | D, I | Planned: D: boot log with the value read | Planned |
| SRS-MPU-002 | `mpu6050_init()` shall wake the sensor and select the X-gyro PLL as clock by writing `PWR_MGMT_1` (0x6B) = 0x01. The reset value is 0x40, sleep (RM 3, 4.28). | — | D | Planned: D: read-back value in the boot log | Planned |
| SRS-MPU-003 | `mpu6050_init()` shall write `SMPLRT_DIV` (0x19) = 0x09 (100 Hz), `CONFIG` (0x1A) = 0x03 (low-pass 44 Hz accel / 42 Hz gyro), and `GYRO_CONFIG` (0x1B) and `ACCEL_CONFIG` (0x1C) for the ranges chosen by the caller (±250/500/1000/2000 °/s, ±2/4/8/16 g; any other value returns `ESP_ERR_INVALID_ARG`), without relying on reset values: an ESP32 reset does not reset the sensor. | — | D | Planned: D: also after a reset with other settings left in the sensor | Planned |
| SRS-MPU-004 | `mpu6050_init()` shall read back every register written by SRS-MPU-002 and SRS-MPU-003 and return `ESP_ERR_INVALID_RESPONSE` on a mismatch. | — | D, I | Planned: D: matching case. Mismatch: inspection | Planned |
| SRS-MPU-005 | On any `mpu6050_init()` error the sensor shall be left detached: device removed from the bus and no usable handle. | — | D, I | Planned: D: SDA removed at boot | Planned |
| SRS-MPU-006 | Every public function shall return `ESP_ERR_INVALID_ARG` for a NULL pointer, and every function that needs an initialised sensor shall return `ESP_ERR_INVALID_STATE` without one. | — | I | Planned: Inspection until a host-side I²C mock exists | Planned |
| SRS-MPU-007 | Every I²C transfer shall be bounded by the caller's `timeout_ms`. | — | D, I | Planned: D: SDA shorted to GND | Planned |
| SRS-MPU-008 | Acceleration and angular rate of one sample shall be read in one burst 0x3B–0x48, so all axes come from the same sampling instant (RM 4.17). The temperature bytes 0x41–0x42 are discarded. | — | I | Planned: Inspection; bus capture if a logic analyser is available | Planned |
| SRS-MPU-009 | Raw values shall be decoded MSB first as 16-bit two's complement (RM 4.17, 4.19). | — | T, D | Planned: T: 0x0000, 0x7FFF, 0x8000, 0xFFFF. D: sign changes when the board is turned over | Planned |
| SRS-MPU-010 | Raw values shall be converted in integer arithmetic to mg and 0.01 °/s with the sensitivity of the configured range (RM 4.17, 4.19), rounded to the nearest unit, without overflow for any 16-bit input. | — | T, A | Planned: T: range ends, zero and rounding cases for every range against an independent Python reference | Planned |
| SRS-MPU-011 | The read function shall return `ESP_ERR_INVALID_RESPONSE` if `PWR_MGMT_1` no longer holds 0x01. A sensor that lost power restarts in sleep mode (0x40) and would otherwise deliver stale or zero data as valid. | — | D | Planned: D: VCC removed and restored while running | Planned |
| SRS-MPU-012 | The driver shall take bus, address, clock and timeout from the caller and shall not depend on `app_config.h` (ADR-012). | — | I | Planned: The QEMU test app builds the component without `main/` | Planned |
| SRS-MPU-013 | The driver shall provide a gyro zero calibration that averages a caller-defined number of samples per axis and stores the result as the offset. It is called with the sensor at rest. | — | T, D | Planned: T: averaging with given samples. D: offsets in the boot log | Planned |
| SRS-MPU-014 | The calibration shall be rejected with an error, leaving the stored offsets unchanged, if on any axis the spread (max - min) of the samples or the absolute average exceeds its limit. A slow constant rotation within the average limit cannot be told apart from an offset. | — | T, D | Planned: T: spread, average and accepted cases. D: board moved during the calibration | Planned |
| SRS-MPU-015 | Reported angular rates shall have the stored offset subtracted, without overflow. Before a successful calibration the offset is 0. | — | T, D | Planned: T: range ends with maximum offset. D: at rest the mean rate is close to 0 after calibration | Planned |

## 4. Application integration (`main/`)

| ID | Requirement | Implemented in | Method | Evidence | Status |
|---|---|---|---|---|---|
| SRS-APP-001 | The application shall start one BMP280 forced measurement per heartbeat (`APP_HEARTBEAT_PERIOD_MS`, 1 s) unless the previous one is still pending. | `bmp_start()`, `app_main()` | D, I | D: one sample per second in the log (2026-12-02/03). The sample period has not been measured (Step 10) | Partial |
| SRS-APP-002 | The application shall poll a pending measurement every main-loop cycle (10 ms) and abandon it once `APP_BMP280_READ_TIMEOUT_US` (30 ms) have passed since the start, logging a warning with `tries` and `wait_us`. | `bmp_poll()` | I | Timeout path not tested (README "Known issues") | Inspection only |
| SRS-APP-003 | A BMP280 init failure or a measurement error shall not stop the main loop; the heartbeat shall continue. | `app_main()`, `bmp_start()`, `bmp_poll()` | D | D: SDA removed at boot and while running → error logged, heartbeat continues, samples resume after reconnect without re-init (2026-12-02) | Verified |
| SRS-APP-004 | Each successful measurement shall be logged as integers: `temp_centi_c`, `press_pa`, `adc_t`, `adc_p`, `tries`, `wait_us`. | `bmp_poll()` | D | D: `sample temp_centi_c=2393 press_pa=89304 adc_t=532592 adc_p=397264 …` (2026-12-03); the cross-check tool parses this line | Verified |
| SRS-APP-005 | The application shall not start an I²C transfer to the MPU-6050, including the bus scan, earlier than 100 ms after `esp_timer` starts. The sensor needs up to 100 ms after power-up for register access (PS 6.3), and `esp_timer` starts after power-up, so the wait is conservative. | — | D | Planned: D: cold start (USB unplugged and replugged), repeated 10 times: 0x68 found and init OK every time | Planned |
| SRS-APP-006 | The application shall read the MPU-6050 once per heartbeat and log the result as integers: acceleration in mg and angular rate in 0.01 °/s for X, Y and Z. | — | D | Planned: D: board at rest in different orientations: the axis pointing up or down reads about ±1000 mg | Planned |
| SRS-APP-007 | An MPU-6050 init or read failure shall stop neither the main loop nor the BMP280 measurements, and a BMP280 failure shall not stop the MPU-6050 readings. | — | D | Planned: D: each sensor disconnected in turn | Planned |
| SRS-APP-008 | The application shall run the gyro calibration once at boot. If it is rejected, the application shall log a warning, continue with offset 0, and show in every MPU-6050 sample line whether the data is calibrated. | — | D | Planned: D: boot at rest and boot while moving the board | Planned |

Known limitation: a failed measurement is dropped without retry or re-init, and there is no DEGRADED mode yet
(deviation DEV-004, closed by Step 8).

## 5. Non-functional requirements

| ID | Requirement | Implemented in | Method | Evidence | Status |
|---|---|---|---|---|---|
| SRS-NFR-001 | The measurement path (driver, compensation, logging) shall use no floating-point arithmetic. The ESP32-C3 has no FPU. | `components/bmp280/`, `main/main.c` | I, A | `-Wdouble-promotion` in `main`, `bmp280` and the test app; CI fails on any warning in project code | Verified |
| SRS-NFR-002 | Project code shall not allocate heap memory after init. The ESP-IDF I²C allocations at boot are the only exception (deviation DEV-003). | `components/bmp280/`, `main/` | I | DEV-003 review of `i2c_master.c`: register transfers do not allocate | Verified |

## 6. Verification summary

| Status | Count | IDs |
|---|---|---|
| Verified | 8 | BMP-003, BMP-007, BMP-010, BMP-012, APP-003, APP-004, NFR-001, NFR-002 |
| Partial | 6 | BMP-001, BMP-002, BMP-004, BMP-008, BMP-011, APP-001 |
| Inspection only | 4 | BMP-005, BMP-006, BMP-009, APP-002 |
| Planned | 19 | MPU-001 to MPU-015, APP-005 to APP-008 |

Planned to close the gaps: argument and state checks (BMP-005) and the error mapping of `bmp280_compensate()`
(BMP-011) need a host-side I²C mock; the timeout, reset and stuck-bus paths (BMP-006, BMP-008, BMP-009, APP-002)
are board tests for Step 8 (sensor disconnect scenario).

## 7. Revision history

| Date | Change |
|---|---|
| 2026-12-03 | First draft: BMP280 driver, its application integration, two non-functional requirements. |
| 2026-12-12 | Traceability tags added to code and tests; the board sample test added to the evidence of SRS-BMP-011. No requirement or status changed. |
| 2026-12-12 | MPU-6050 requirements (SRS-MPU-001…015, SRS-APP-005…008) added before the implementation; status *Planned* introduced. |
