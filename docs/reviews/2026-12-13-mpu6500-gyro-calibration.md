# Review: MPU-6500 gyroscope zero calibration (Step 6 task 4) | Date: 2026-12-13 | Firmware: branch feat/mpu6500-gyro-calibration (uncommitted, base 672d3b7) | Reviewer: independent agent (`.claude/agents/firmware-reviewer.md`)

Checks run by the reviewer: full firmware build (0 warnings), `mpu6500_calib.c` and `mpu6500_convert.c` with `-Wconversion
-Wsign-conversion -fanalyzer` (0 warnings), QEMU test app (20/20) with 4 deliberate faults, clang-format 18.1.8 (pass),
`mpu6500_crosscheck.py` with synthetic and board logs. Not run: Cppcheck/MISRA (CI only), board tests.

| ID | File | Severity | Rule | Finding | Disposition |
|----|------|----------|------|---------|-------------|
| R-01 | main.c, `mpu_calibrate()` | Minor | F5 (Required) | One failed I2C transfer ended the calibration for the whole session. | Fixed: every failure is repeated, at most 5 attempts. Tested on the board afterwards (SDA removed during the calibration) |
| R-02 | mpu6500.h, README | Minor | Documentation | "4 times too large" after a power loss is wrong once an offset is subtracted. | Fixed. The check itself is SRS-MPU-011 (planned) |
| R-03 | mpu6500_convert.h | Minor | F3 (Required) | `mpu6500_gyro_to_counts()` was outside the scope of DEV-005. | DEV-005 extended |
| R-04 | Unit tests | Minor | Test coverage | Exchanged limits and a missing offset reset in `mpu6500_init()` passed all tests. | Fixed: limit conversion moved to `mpu6500_gyro_calib_make_limits()`, two tests added |
| R-05 | mpu6500.c | Minor | MISRA 13.5 (Required) | Side effect in the right operand of a logical OR. | Fixed |
| R-06 | README, SRS-APP-008 | Minor | Evidence | Calibration after a cold start not shown and not stated. | Fixed: 3 cold starts tested afterwards |
| R-07 | app_config.h | Minor | Evidence | Unconfirmed cause of a rejected calibration written as fact. | Fixed |
| R-08 | SRS, mpu6500.c | Minor | Traceability | Stale test reference, missing tag SRS-MPU-015. | Fixed |
| R-09 | mpu6500_calib.c | Minor | Robustness | A frozen sensor output (spread 0) is accepted. | Documented as limitation in the headers |
| R-10 | mpu6500_crosscheck.py | Minor | Tool correctness | Logs with several boots could be rejected or give false failures. | Fixed: offset valid until the next boot, samples without offset skipped and counted |

Summary: 0 Critical, 0 Major, 10 Minor. Release recommendation: go, provided the CI build and Cppcheck/MISRA jobs pass.
