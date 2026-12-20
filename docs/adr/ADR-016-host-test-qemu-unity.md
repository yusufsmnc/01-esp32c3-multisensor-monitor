# ADR-016: Hardware-free unit tests — ESP-IDF QEMU (esp32c3) + Unity in a separate test app

- **Status:** accepted
- **Date:** 2026-12-03
- **Implemented in:** `test/bmp280_compensate_qemu/`

## Context

The BMP280 compensation is a pure C module (`components/bmp280/bmp280_compensate.c`, ADR-015). It was verified on
the board only (18/18 samples within ±0.02 °C / ±2 Pa of the datasheet double formula), so the overflow and
out-of-range paths were untested. The development PC has no host C compiler. The goal is to run edge-case inputs
repeatably without the board. Espressif's QEMU fork (`qemu-riscv32`, `esp_develop_9.2.2_20260417`, machine
`esp32c3`) is already installed with ESP-IDF v6.1.1.

## Options

1. **MinGW-w64 gcc + Unity on the PC.** Fast, but an extra install and a different compiler and ABI (x86-64): the
   code under test is not built the way it runs on the target.
2. **ESP-IDF `linux` target.** Not supported natively on Windows (needs WSL).
3. **ESP-IDF QEMU (esp32c3) + Unity.** Built with the same RISC-V toolchain and flags as the firmware, no board
   needed. Cannot test I²C or other hardware paths.

## Decision

Option 3, as a separate test app `test/bmp280_compensate_qemu/`:

- `EXTRA_COMPONENT_DIRS` points at `../../components`, so the firmware's own `bmp280` component is built (no
  copy); `MINIMAL_BUILD ON`.
- Console on **UART0**. The firmware's console is USB-Serial/JTAG (the SuperMini has no USB-UART bridge); in QEMU
  that output never appears: the ROM banner ends at `entry 0x403cbf1a` because the ROM also prints to UART0, while
  the bootloader and app write to USB-Serial/JTAG, which QEMU does not show. The firmware configuration is
  unchanged.
- Unity `UNITY_BEGIN` / `RUN_TEST` / `UNITY_END` from `app_main`; `setUp` / `tearDown` are defined in the test file
  because the ESP-IDF unity component does not define them.
- Expected values do not come from the firmware: they are the datasheet integer formula (section 3.11.3)
  evaluated in Python with unbounded integers and C-style truncating division. The board sample also agrees with
  the datasheet double formula (appendix 8.1).
- Run: `idf.py qemu` in the test app folder (quit with `Ctrl+A`, `X`).

## Consequences

- Test 1 (board sample) passed in QEMU on 2026-12-03 (`1 Tests 0 Failures`). Edge-case tests (raw range ends,
  int32-overflow calibration, negative pressure → 0, `dig_P1 = 0` → 0) passed in QEMU on 2026-12-03
  (`6 Tests 0 Failures 0 Ignored`).
- **Open:** the upper guard of `bmp280_comp_pressure()` (result > `UINT32_MAX`) is untested. A search on
  2026-12-03 (`dig_P1` 400–1199 × extreme `dig_P8`/`dig_P9`, `adc_P = 0`, board calibration) found no input that
  reaches it without first overflowing int64 in `dig_P9 * (p >> 13) * (p >> 13)`, which is undefined behaviour.
  The guard is therefore only reached after UB; this needs a separate decision (for example a lower bound on
  `dig_P1` at init, or a range check on `p` before that product).
- I²C, timing and driver error paths are not covered by QEMU; they stay board tests. (Update 2026-12-20: driver error
  paths are now tested with a simulated bus, see ADR-024. Timing and electrical faults stay board tests.) QEMU reports chip revision
  v0.3, the board is v0.4.
- Running the tests in CI is not tried yet (whether the CI container ships `qemu-riscv32` is unverified).
- Coverage (gcov) not measured.
