# Review: MPU-6500 leftover registers (ADR-021) | Date: 2026-12-13 | Firmware: branch feat/mpu6500-clear-stale-registers (uncommitted, base 92e421a) | Reviewer: independent agent (`.claude/agents/firmware-reviewer.md`)

Checks run by the reviewer: compile of `mpu6500.c` with the project flags plus `-Wconversion -Wswitch-enum` (0 warnings),
clang-format 18.1.8 (pass), registers against RM-MPU-6500A rev. 2.1, SRS counts. Not run: full build, Cppcheck/MISRA
(CI only), QEMU tests (no changed file covered), board tests.

| ID | File | Severity | Rule | Finding | Disposition |
|----|------|----------|------|---------|-------------|
| R-01 | ADR-021 | Minor | Documentation | "No time given" for the device reset is wrong: RM 4.34 gives 100 ms + 100 ms, written for SPI. | Fixed |
| R-02 | mpu6500.c, `clear_leftovers()` | Minor | Comment accuracy | The DMP stops only after its current processing round, so writing `USER_CTRL` first does not guarantee that it has stopped. | Fixed |
| R-03 | mpu6500.c, `mpu6500_init()` | Minor | Diagnosability | `init: configure failed` covers three steps; the failing one can only be inferred from the missing log lines. | Open: next driver change, with R-06 |
| R-04 | mpu6500.c, SRS-MPU-017 | Minor | F5 | A failed read of the accelerometer offsets aborts init, but this was not stated as a decision. | Fixed: stated in SRS-MPU-017, ADR-021 and the code |
| R-05 | mpu6500.c, `clear_leftovers()` | Minor | T6 | Bare indices for the gyroscope offset bytes. | Fixed: named indices |
| R-06 | mpu6500.c, `mpu6500_init()` | Minor | C9 (Advisory) | 67 lines, guideline is about 60. | Open: next driver change, with R-03 |
| R-07 | mpu6500.c | Minor | Traceability | File header outdated, `be16()` without `Implements:` tag. | Fixed |

Summary: 0 Critical, 0 Major, 7 Minor. Release recommendation: go, provided the CI Cppcheck/MISRA job passes.
