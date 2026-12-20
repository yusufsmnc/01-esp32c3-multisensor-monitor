# Review: BMP280 driver tests on a simulated I2C bus  |  Date: 2026-12-20  |  Firmware: 0.5.0, branch `test/i2c-driver-mock` (uncommitted, on `7576075`)  |  Reviewer: independent agent (`firmware-reviewer`)

Checks run by the reviewer: build without compiler warnings, 15/15 tests pass in QEMU, clang-format clean, 12 driver faults
of its own built in one at a time (3 detected, 9 not: S1 to S9). Cppcheck/MISRA not run. Findings condensed from the report.

| ID | File | Severity | Rule | Finding | Disposition |
|----|------|----------|------|---------|-------------|
| R-01 | `test_bmp280_driver.c`, SRS-BMP-008 | Major | SRS section 2 | The "one burst" clause is not proven: a driver that reads pressure and temperature in two transfers passes (S1). Check the transfer count or start and length of a successful read. | Fixed: transfer count of a successful read checked |
| R-02 | `bmp280.c` init clean-up, SRS-BMP-004, README | Major | SRS-BMP-004 | If `i2c_master_bus_rm_device()` fails, the driver drops its handle and the device stays attached. The requirement is marked Verified and the README says "device removed" for this case too. State the exception; assert the real result. No realistic cause found. | Fixed: exception written into SRS-BMP-004 and README, attached count and log line asserted |
| R-03 | `test_bmp280_driver.c`, SRS-BMP-004 | Major | CERT EXP33-C | `setUp()` zeroes the sensor, so no test proves that init clears an old handle: without `sensor->dev = NULL` all tests pass (S2). Start the argument-error and add-failure cases with a non-NULL handle. | Fixed: every test starts with garbage in the instance |
| R-04 | `test_bmp280_driver.c`, SRS-BMP-006, README | Major | SRS-BMP-006 | Four tests call `setUp()` inside the test, which resets the counters, so `tearDown()` sees only the last iteration. A transfer with timeout -1 (S6) and a double removal (S5) in the BME280 branch pass. Run the common checks before every reset. | Fixed: `restart()` runs the checks before each reset inside a test |
| R-05 | `test_bmp280_driver.c`, `fake_i2c.c` | Minor | SRS-BMP-012 | 10-bit addressing (S3) and disabled ACK check (S4) pass; the fake accepts `scl_speed_hz = 0`. | Fixed: address length and ACK flag checked, the fake rejects clock 0 |
| R-06 | `test_bmp280_driver.c` | Minor | DS tables 10, 19 | Mode `10` (also forced, S8) and `im_update` (S7) are not covered. Add `ctrl_meas` = 0x26 and status = 0x01. | Fixed: both cases added |
| R-07 | SRS-BMP-001 | Minor | SRS section 2 | The 0x60 log line has no automated check (S9) and no quoted, dated evidence. | Fixed: log text checked by `test_init_logs_bme280_by_name` |
| R-08 | SRS-BMP-007, SRS-BMP-012 | Minor | Traceability | Tests carry the `Verifies:` tags, the SRS rows do not list them. | Fixed: both rows extended |
| R-09 | `fake_i2c.h` | Minor | Documentation | The misuse counter also counts calls the real driver accepts (write length other than 2, second device, more than 64 transfers). List what is counted. | Fixed: list of counted calls in the header |
| R-10 | README | Minor | Evidence | The "16 errors" claim names only three examples and suggests more detection than found. Record the list or the limits. | Fixed: list below, README links to it |
| R-11 | `mpu6500.c`, ADR-016 | Minor | Documentation | Both still describe the old mock plan and contradict ADR-024. | Fixed: comment corrected, note added to ADR-016 |

Summary: 0 Critical, 4 Major, 7 Minor. Release recommendation: no-go until the Major findings are closed (test and document
changes only); no defect found in the normal driver behaviour.

## Check after the fixes (2026-12-20, by the author, not by the reviewer)

16/16 tests pass in QEMU. The firmware build has no warnings in project code and the same size as 0.5.0. Each error below was built into a copy of
`bmp280.c` alone; all 25 made at least one test fail.

- **Author's list (also found by the first version of the tests):** read-back ignores `config`; read-back ignores
  `ctrl_meas`; no `dig_T1` zero check; no `dig_P1` zero check; fixed read timeout; fixed write timeout; device not removed on
  error; clean-up error replaces the first error; `config` written before sleep mode; mode bits ignored; `measuring` ignored;
  only all-zero oversampling fields detected; low nibble of xlsb kept; invalid pressure not mapped to an error; start without
  init check; BME280 accepted.
- **Reviewer's list (missed by the first version):** S1 data read in two transfers; S2 old handle not cleared; S3 10-bit
  address; S4 ACK check disabled; S5 device removed twice; S6 transfer with infinite timeout; S7 `im_update` taken as
  measuring; S8 mode mask 0x01; S9 BME280 not named in the log.
