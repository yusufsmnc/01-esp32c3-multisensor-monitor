# Review: MPU-6500 detection of lost settings (Step 6 task 5, SRS-MPU-011) | Date: 2026-12-20 | Firmware: branch feat/mpu6500-power-loss-check (uncommitted, base 5d2589d) | Reviewer: independent agent (`.claude/agents/firmware-reviewer.md`)

Checks run by the reviewer: `mpu6500.c` with `-Wconversion -Wsign-conversion -Wswitch-enum -fanalyzer` (0 warnings),
clang-format 18.1.8 (pass), register values against RM and PS, ESP-IDF `i2c_master.c` error paths, SRS counts, README sizes
against the map file. Not run: full build, QEMU tests, Cppcheck/MISRA (CI only), board tests.

| ID | File | Severity | Rule | Finding | Disposition |
|----|------|----------|------|---------|-------------|
| R-01 | mpu6500.h | Minor | Documentation, DEV-003 | The header told the caller to remove the device before a new init, but the API has no function for it; a second init leaks the I2C device. | Documented: no recovery through the API yet, do not call init again. A detach/re-init path is needed in Step 8 |
| R-02 | deviations.md, logging.md | Minor | F5 (Required) | DEV-004 did not cover lost settings: permanent until a reset, two warnings per second. | Fixed: both documents extended |
| R-03 | mpu6500.h, `mpu6500_calibrate_gyro()` | Minor | Documentation | Lost settings missing from the description of the calibration errors. | Fixed |
| R-04 | mpu6500.h, SRS-MPU-011 | Minor | Documentation (RM 4.5, 4.8) | "Without filter" is wrong: with the reset values the filters are 250 Hz and 460 Hz wide. | Fixed |
| R-05 | SRS-MPU-004 | Minor | Traceability | `settings_match()` missing in the "Implemented in" column. | Fixed |
| R-06 | mpu6500.c, `settings_match()` | Minor | M2 (Required), CERT ARR30-C | Expected length of the read-back not visible in the declaration. | Fixed: declared as `readback[MPU6500_SETTINGS_LEN]` |

Summary: 0 Critical, 0 Major, 6 Minor. Release recommendation: go, provided the CI build, format and Cppcheck/MISRA jobs pass.
