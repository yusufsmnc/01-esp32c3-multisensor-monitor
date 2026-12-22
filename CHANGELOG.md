# Changelog

All notable changes to this project are documented in this file.

The format is based on [Keep a Changelog](https://keepachangelog.com/en/1.1.0/),
and this project adheres to [Semantic Versioning](https://semver.org/spec/v2.0.0.html).

## [Unreleased]

### Added

- BMP280 driver tests on a simulated I2C bus in QEMU (`test/bmp280_driver_qemu/`, `test/components/fake_i2c/`, ADR-024):
  16 tests of the init, read and argument error paths. The firmware behaviour is unchanged.
- MPU-6500 driver tests on the same simulated bus (`test/mpu6500_driver_qemu/`): 20 tests of init, readout, detection of
  lost settings, calibration sampling and argument checks. The firmware behaviour is unchanged.
- LCD driver component (`components/lcd1602/`): initialises a 16x2 HD44780 display over a write-only 4-bit interface and
  writes text at a position.
- LCD page 1 (`components/lcd_page/`): temperature, pressure and the state of both sensors, updated once per second. Dashes
  and `ERR` replace the values of a failed sensor. 11 QEMU tests (`test/lcd_page_qemu/`). The heartbeat log line has a new
  field `lcd_us`, the duration of the update.
- LCD driver tests on a simulated display in QEMU (`test/lcd1602_driver_qemu/`, `test/components/fake_lcd/`): 16 tests of
  the init sequence, bus timing, ESP32 resets in the middle of a transfer and argument checks.

## [0.5.0] - 2026-12-20

### Added

- The GY-521 module labelled MPU-6050 carries an MPU-6500 (WHO_AM_I 0x70, found by the driver's identity check);
  requirements and driver target the MPU-6500 (ADR-019).
- IMU requirements in `docs/SRS.md` (SRS-MPU-001…015, SRS-APP-005…008), written before the implementation.
- MPU-6500 driver component (`components/mpu6500/`): attaches the sensor to the I2C bus and accepts it only if
  WHO_AM_I (0x75) reads 0x70; on any init error the device is removed from the bus again.
- MPU-6500 settings (ADR-020): configurable ranges (default ±8 g / ±1000 °/s), 100 Hz sample rate, 41 Hz low-pass
  filters; the written registers are read back and compared at init.
- MPU-6500 init clears gyroscope offsets, `FIFO_EN` and `USER_CTRL` left by an earlier firmware, and logs the
  accelerometer offset registers without changing them (ADR-021).
- MPU-6500 raw readout: all axes in one burst (0x3B–0x48), logged once per second in sensor counts. Init errors name
  the failing step.
- MPU-6500 unit conversion: acceleration in mg and angular rate in 0.01 °/s, integer arithmetic, rounded to nearest, for
  every configurable range; logged once per second next to the raw counts. Unit tests in `test/mpu6500_convert_qemu/`.
- MPU-6500 gyroscope zero calibration at boot: 100 samples at rest are averaged and subtracted from every sample. Rejected
  if the board moves or the offset is implausible; a failed attempt is repeated (at most 5 attempts of about 1 s each); each sample
  line shows `calibrated=0|1`.
- MPU-6500 read rejects the sample with `ESP_ERR_INVALID_RESPONSE` if the sensor no longer holds its settings, for example
  after a power loss of the sensor alone (SRS-MPU-011). No automatic re-init yet.
- No I2C transfer, including the boot scan, before 100 ms after the start of `esp_timer`: the MPU-6500 needs up to
  100 ms after power-up for register access (SRS-APP-005).
- English version of ADR-023 (the driver only reports lost settings) in `docs/adr/`.

## [0.4.0] - 2026-12-12

### Added

- BMP280 driver component (`components/bmp280/`): attaches the sensor to the I2C bus and verifies the chip ID (register 0xD0 = 0x58); a BME280 (0x60) or unknown ID is reported and rejected. On any init error the device is removed from the bus again. Configuration is passed in by the application (ADR-012).
- `app_i2c_get_bus()` so sensor drivers can attach to the bus owned by `app_i2c`.
- BMP280 calibration readout: `bmp280_init()` reads the 24-byte trimming block (0x88–0x9F) in one burst, decodes the
  little-endian values explicitly (no `memcpy` onto the struct; signed values converted without implementation-defined
  casts), rejects a block with `dig_T1` or `dig_P1` equal to 0 (`ESP_ERR_INVALID_RESPONSE`) and logs the coefficients once.
- BMP280 measurement settings (ADR-013): `bmp280_init()` puts the sensor to sleep with temperature and pressure
  oversampling x1 (`ctrl_meas` 0xF4 = 0x24), then writes `config` 0xF5 = 0x00 (IIR filter off) and reads both back;
  a mismatch fails init with `ESP_ERR_INVALID_RESPONSE`. Sleep is written first because an ESP32 reset does not
  power-cycle the sensor. New `write_reg()` bus seam (one register per I2C write).
- BMP280 raw readout: `bmp280_start_measurement()` writes forced mode (`ctrl_meas` = 0x25) and returns at once;
  `bmp280_read_raw()` reads status and `ctrl_meas` in one burst and returns `ESP_ERR_NOT_FINISHED` until the sensor
  is back in sleep mode with `measuring` = 0 (the mode bits we set and the sensor clears mark a fresh result), then
  reads 0xF7–0xFC in one burst and decodes the 20-bit `adc_P`/`adc_T`. Lost oversampling fields (sensor reset) give
  `ESP_ERR_INVALID_RESPONSE`. Split start/read instead of a blocking wait: the FreeRTOS tick is 10 ms and the main
  loop samples the button every 10 ms. The main loop starts a measurement with the heartbeat and polls it in the
  following loops until done or 30 ms after the start (elapsed time, not a loop count), logging `adc_t`, `adc_p`,
  the number of polls and the start-to-result time.
- BMP280 settings read-back mismatch now logs the read and expected bytes.
- Independent review record `docs/reviews/2026-12-02-bmp280-raw-read.md`; temporary deviation DEV-004 (measurement
  state in flags, no degraded mode until Step 8); DEV-003 now names `i2c_master_transmit()`.

- BMP280 compensation (datasheet 3.11.3) in a pure C module `bmp280_compensate.c` (no ESP-IDF headers, host-testable):
  temperature in 0.01 °C with 64-bit intermediates (the datasheet's int32 products can overflow for some calibration
  values), pressure in Pa as Q24.8 with 64-bit arithmetic; a result outside `uint32_t` is returned as 0 instead of being
  truncated. Signed shifts of the reference code replaced by `asr*`/`lsl*` helpers that shift only unsigned values
  (MISRA C Rule 10.1, CERT INT34-C). `bmp280_compensate()` wraps it with `esp_err_t` checks; the main loop logs
  `sample temp_centi_c=… press_pa=…` with the raw values.
- `pc_tools/bmp280_crosscheck.py`: recomputes logged samples with the datasheet's floating-point formula.
- Unit tests for the BMP280 compensation in QEMU (`test/bmp280_compensate_qemu/`, ADR-016): a separate ESP-IDF app
  with Unity, UART0 console, built from the firmware's own `bmp280` component. Six tests (board sample, raw range ends,
  int32-overflow calibration, negative pressure, zero divisor) pass in QEMU.

- BMP280 pressure overflow guards (ADR-017): checked int64 multiplication for the two products that can overflow,
  quotient limit `|p| < 2^37`, result bound proven with `_Static_assert`; each guard returns 0. Three QEMU tests.
  The unreachable `p <= UINT32_MAX` run-time check is removed.
- Software requirements specification `docs/SRS.md` (first draft, BMP280 scope): 18 requirements with
  verification method (IADT), evidence and status; 8 verified, 6 partial, 4 inspection only.
- Traceability tags (`Implements: SRS-…` in code, `Verifies: SRS-…` in the QEMU tests) matching `docs/SRS.md`.
- English versions of ADR-014 (split start/poll) and ADR-015 (compensation) in `docs/adr/`.

### Changed

- `bmp280_calib_t` and `bmp280_raw_t` moved to `bmp280_compensate.h` (included by `bmp280.h`).
- Deviation DEV-003 extended to `i2c_master_bus_add_device()` (init-time heap use).

## [0.3.0] - 2026-11-29

### Added
- First independent review record, `docs/reviews/2026-11-29-barr-c-subset.md`, and ADR-010 in `docs/adr/`.
- Heartbeat log reports the main task's minimum free stack (`stack_free_min_bytes`); task table with period,
  priority and stack size in the README.
- I²C master bus (`app_i2c`, ESP-IDF `i2c_master` driver) with an address scan at boot: logs each device found,
  stops at the first bus error (timeout) instead of probing a stuck bus, and never resets the board on failure.
  Deviation DEV-003 records the driver's init-time heap allocation.
- ADR-011: I²C (GPIO6/7) and LCD (GPIO10/5/4/3/1/0) pin assignment, 3V3 sensor supply, expected addresses
  0x68/0x76; I²C wiring table in `docs/hardware.md`.

### Changed
- Coding standard adopts a Barr-C:2018 subset: operator-precedence rule C10, `g_` prefix for globals,
  module-name prefix for public functions (#22). Only the Barr-C rules written into the standard apply; the
  rules not adopted (120-column limit, `p_`/`pp_`/`b_`/`h_` prefixes, brace placement, cast comments, minimum
  name length) and the `s_` prefix are listed with reasons in `docs/coding-standard.md` §9.
- Naming rules state the `app_main` and `TAG` exceptions and how `const` objects are named.

### Fixed
- `TAG` in `main.c` is now `static const char *const`, as `docs/logging.md` (L1) and the naming rules
  already required (#22).
- A button held at boot no longer logs the time since boot as its hold time on release; the line says
  `held_ms=unknown` instead.

## [0.2.0] - 2026-11-28

### Added
- On-board blue LED (GPIO8, active LOW) blinking with the 1 s heartbeat (#18).
- BOOT button (GPIO9, active LOW) sampled every 10 ms with a 30 ms counter-based debounce;
  logs press count and hold time (#18).
- Log format standard `TAG: event: detail key=value (err=NAME/0xHEX)`, see `docs/logging.md` (#19).
- Hardware notes and pin table (`docs/hardware.md`).
- CI: clang-format 18.1.8 check and Cppcheck MISRA C:2012 addon check, both required on `main`
  (#16, #17). Deviations recorded in `docs/deviations.md`.
- README, CHANGELOG and MIT license.

### Changed
- Main loop period 1 s → 10 ms; heartbeat kept at 1000 ms (#18).
- Extra compiler warnings for project code: `-Wextra -Wshadow -Wdouble-promotion` (#16).

## [0.1.0] - 2026-11-25

### Added
- Boot banner: firmware version, IDF version, chip model/revision, flash size, reset reason (#13).
- 1 s heartbeat log with uptime (#13).
- Console on the internal USB-Serial/JTAG; 4 MB flash configuration (#13).
- CI: ESP-IDF v6.1.1 build (warnings in project code fail the build) and Cppcheck (#14, #15).

[Unreleased]: https://github.com/yusufsmnc/01-esp32c3-multisensor-monitor/compare/v0.5.0...HEAD
[0.5.0]: https://github.com/yusufsmnc/01-esp32c3-multisensor-monitor/compare/v0.4.0...v0.5.0
[0.4.0]: https://github.com/yusufsmnc/01-esp32c3-multisensor-monitor/compare/v0.3.0...v0.4.0
[0.3.0]: https://github.com/yusufsmnc/01-esp32c3-multisensor-monitor/compare/v0.2.0...v0.3.0
[0.2.0]: https://github.com/yusufsmnc/01-esp32c3-multisensor-monitor/compare/v0.1.0...v0.2.0
[0.1.0]: https://github.com/yusufsmnc/01-esp32c3-multisensor-monitor/releases/tag/v0.1.0
