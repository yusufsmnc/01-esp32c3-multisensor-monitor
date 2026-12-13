# Review: MPU-6500 unit conversion (Step 6 task 3b) | Date: 2026-12-13 | Firmware: branch feat/mpu6500-unit-conversion (uncommitted, base 700d7f7) | Reviewer: independent agent (`.claude/agents/firmware-reviewer.md`)

Checks run by the reviewer: full firmware build (0 warnings), `mpu6500_convert.c` with `-Wconversion` in addition
(0 warnings), QEMU test app (7/7), clang-format 18.1.8 (pass), every 16-bit input in all ranges against exact fractions
(0 mismatches), sensitivities against PS-MPU-6500A rev. 1.1. Not run: Cppcheck/MISRA (CI only), board tests.

| ID | File | Severity | Rule | Finding | Disposition |
|----|------|----------|------|---------|-------------|
| R-01 | test_mpu6500_convert.c | Minor | Test coverage | Every test used the same index for both ranges: with the two `switch` operands exchanged, all 7 tests still passed. | Fixed: all 16 combinations tested |
| R-02 | SRS-MPU-006, SRS-MPU-010 | Minor | Traceability | `mpu6500_convert()` untested; the stated reason (I²C mock needed) does not apply to it. | Fixed: tests for arguments, state and ranges; SRS updated |
| R-03 | mpu6500_convert.h | Minor | F3 (Required) | `mpu6500_decode()` and `mpu6500_to_units()` do not check for NULL. | Deviation DEV-005; SRS-MPU-006 limited to the driver API |
| R-04 | README, mpu6500.h | Minor | Documentation | The power-loss limitation was described for raw values only. | Fixed. The check itself is SRS-MPU-011 (planned) |
| R-05 | logging.md | Minor | Consistency | "One sample line per sensor", but the MPU-6500 logs two. | Fixed: rule extended |
| R-06 | README | Minor | Documentation | Rounding ties claimed for the gyroscope, which has none. | Fixed |
| R-07 | README, SRS-APP-006 | Minor | Evidence | The Python check behind "84/84" was not in the repository. | Fixed: `pc_tools/mpu6500_crosscheck.py` |
| R-08 | main.c, `app_main()` | Minor | Traceability | Tag SRS-APP-006 missing. | Fixed |

Summary: 0 Critical, 0 Major, 8 Minor. Release recommendation: go, provided the CI build and Cppcheck/MISRA jobs pass.
