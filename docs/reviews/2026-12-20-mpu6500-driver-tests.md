# Review: MPU-6500 driver tests on the simulated I2C bus  |  Date: 2026-12-20  |  Firmware: 0.5.0, branch `test/mpu6500-driver-mock` (uncommitted, on `9e20bf3`)  |  Reviewer: independent agent (`firmware-reviewer`)

Checks run by the reviewer: build without compiler warnings in project code, 16/16 tests pass in QEMU, clang-format clean,
18 driver faults of its own built in one at a time (7 detected, 11 not: S1 to S11). Register addresses and values compared
with the MPU-6500 documents: no error found. Cppcheck/MISRA not run. Findings condensed from the report.

| ID | File | Severity | Rule | Finding | Disposition |
|----|------|----------|------|---------|-------------|
| R-01 | `test_mpu6500_driver.c`, SRS-MPU-011 | Major | SRS section 2 | Two transfers before a rejection do not prove that the data is read before the settings: a driver that reads the settings first and compares at the end passes (S1). | Fixed: registers change between the two transfers, order of the transfers checked |
| R-02 | `test_mpu6500_driver.c`, SRS-MPU-010 | Major | SRS-MPU-010 | Only 8 g with 1000 deg/s is converted after an init. Fixed (S8) or exchanged (S9) ranges in the instance pass. | Fixed: conversion checked after init with every range |
| R-03 | `test_mpu6500_driver.c`, README | Major | False test evidence | Only the total time of the calibration is checked; a late (S2), short (S3) or missing (S4) start-up wait passes. No requirement covers the wait. | Fixed: time of each sample checked, requirement added to SRS-MPU-013 |
| R-04 | `test_mpu6500_driver.c` | Minor | SRS-MPU-013, 014 | All samples are equal, so a driver that uses only the first one passes (S5); a sample count cut to 8 bits passes (S11). | Fixed: changing samples, movement in the last sample, 260 samples |
| R-05 | `test_mpu6500_driver.c` | Minor | SRS-MPU-011 | Lost settings are simulated only as 0x00; "any register reads 0x00" passes as check (S10). | Fixed: wrong values other than 0x00, and an init with 2 g / 250 deg/s |
| R-06 | `test_mpu6500_driver.c`, SRS-MPU-017 | Minor | Traceability | Address (S6) and byte positions (S7) of the accelerometer offsets are not checked; the SRS row does not list the tests. | Fixed: log text checked, row extended |
| R-07 | README | Minor | Documentation | "Init works again afterwards" was tested only after a failure of transfer 22. | Fixed: tested after each of the 22 |
| R-08 | SRS-MPU-008 | Minor | SRS section 2 | The purpose "all axes belong together" is not verified but part of a Verified requirement. | Fixed: purpose moved out of the requirement and marked as not verified |
| R-09 | `docs/SRS.md` | Minor | Documentation | Section 3a still marked "implementation in progress". | Fixed |
| R-10 | `.clangd`, `.vscode/settings.json` | Minor | Change scope | Untracked local files, not excluded by `.gitignore`. | Not part of this change: not committed |

Summary: 0 Critical, 3 Major, 7 Minor. Release recommendation: no-go until the Major findings are closed (test and document
changes only); no defect found in the driver.

## Check after the fixes (2026-12-20, by the author, not by the reviewer)

20/20 tests pass in QEMU; the BMP280 driver tests, which use the same simulated bus, pass 16/16. Each error below was built
into a copy of `mpu6500.c` alone. 56 of 57 made at least one test fail.

- **Not detected:** `mpu6500_calibrate_gyro()` without its own init check. `mpu6500_read_raw()` makes the same check, so the
  caller still gets `ESP_ERR_INVALID_STATE` without bus traffic, only about 60 ms later. Accepted.
- **Reviewer's list (missed by the first version):** S1 settings read first, compared last; S2 start-up wait after the
  samples; S3 start-up wait 30 ms; S4 no start-up wait, 20 ms between samples; S5 only the first sample used; S6
  accelerometer offsets read from 0x06; S7 wrong positions in that block; S8 stored ranges fixed; S9 stored ranges
  exchanged; S10 settings "lost" when any register reads 0x00; S11 sample count in 8 bits.
- **Author's list (45, also found by the first version):**
  MPU-6050 accepted; PWR_MGMT_1 not written; PWR_MGMT_2 not written; PWR_MGMT_2 written before PWR_MGMT_1; last
  settings register not written; wrong sample rate divider; wrong accelerometer filter; wrong code for the widest
  ranges; gyro range taken from accel range; unknown gyro range accepted; unknown accel range accepted; read-back
  ignores PWR_MGMT_1; read-back ignores PWR_MGMT_2; init read-back ignores settings; settings comparison skips the
  last; settings comparison skips the first; clearing ignores USER_CTRL; clearing ignores FIFO_EN; clearing ignores
  low offset bytes; last gyro offset byte not cleared; accelerometer offsets written; accel offset read error ignored;
  device not removed on error; device removed twice; clean-up error replaces the first; old handle not cleared; old
  gyro offset not cleared; range not stored in the instance; fixed read timeout; fixed write timeout; fixed address;
  fixed clock; 10-bit address; ACK check disabled; settings checked before the data; settings not checked; lost
  settings only logged; data read in two transfers; output written before the check; read without init check; no gyro
  start-up wait; no wait between samples; one calibration sample fewer; calibration ignores read errors; rejected
  calibration returns OK.
