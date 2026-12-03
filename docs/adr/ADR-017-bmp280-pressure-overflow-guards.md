# ADR-017: BMP280 pressure — int64 overflow guards and a compile-time result bound

- **Status:** accepted
- **Date:** 2026-12-03
- **Implemented in:** `components/bmp280/bmp280_compensate.c` (`mul_s64_checked()`, `PRESS_P_ABS_LIMIT`, `bmp280_comp_pressure()`)

## Context

The QEMU tests (ADR-016) showed that the run-time check `p <= UINT32_MAX` could only be reached after an int64
overflow. A worst-case analysis over the full input range (16-bit calibration, 20-bit `adc_P`, `t_fine` from
−4 194 224 to 4 194 144) found two products of the datasheet code that exceed `INT64_MAX`:
`((1 << 47) + var1) * dig_P1` (up to 2.0e20, 22×) and `((p << 31) - var2) * 3125` (up to 2.0e21, 215×). After the
division `p` is unbounded, so `dig_P9 * (p >> 13)^2` and `dig_P8 * p` can overflow as well. All other
intermediates stay below 0.07 × `INT64_MAX`; with this board's calibration the largest is 0.67×. Calibration and raw
values come over I²C, so corrupted data must not lead to undefined behaviour.

## Options

1. Guard before each overflowing operation, with limits derived from the types.
2. Reject calibration outside a range at init — Bosch publishes no safe range, so the limit would be invented
   (rejected in ADR-015 for the same reason).
3. Record a deviation and leave the code unchanged.

## Decision

Option 1. `mul_s64_checked()` (CERT INT32-C precondition test) for the two products; after the division
`|p| < 2^37`, because `|dig_P9| <= 2^15` then keeps `dig_P9 * (p >> 13)^2 <= 2^63`. Every guard returns 0, the
existing "no valid pressure" value. The unreachable `p <= UINT32_MAX` check is removed (MISRA C Rule 2.1) and
replaced by a `_Static_assert` proving that the result is at most 1 644 691 440 (constant expression written with
divisions, not shifts: MISRA C Rule 10.1). The reachable `p >= 0` check stays.

## Consequences

- QEMU, 2026-12-03: `9 Tests 0 Failures` (three new guard tests; inputs chosen with a Python model so that each
  stops at its own guard; the six earlier tests give the same results).
- Firmware builds (`idf.py build`, 2026-12-03). Not re-run on the board: valid inputs take the same path as before.
- If the limit is changed so that the bound no longer holds, the build fails.
