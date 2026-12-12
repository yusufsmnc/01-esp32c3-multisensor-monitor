# ADR-015: BMP280 compensation — pure C module, unsigned shift helpers, 64-bit intermediates

- **Status:** accepted; the pressure range handling was extended by ADR-017
- **Date:** 2026-12-03
- **Implemented in:** `components/bmp280/bmp280_compensate.c`, `bmp280_compensate()` in `components/bmp280/bmp280.c`

## Context

The raw 20-bit `adc_T` / `adc_P` values must be converted to °C and Pa (datasheet BST-BMP280-DS001 rev. 1.26,
section 3.11.3).

- The reference code shifts values that can be negative: `>>` is implementation-defined (C11 6.5.7p5), `<<` is
  undefined behaviour (C11 6.5.7p4, CERT INT34-C). MISRA C Rule 10.1 forbids shifting signed operands, and the
  Cppcheck MISRA check in CI enforces it.
- The reference temperature code multiplies in int32. With this part's calibration the products peak at 1.94e9
  (below 2^31), but over the full 16-bit calibration range they reach about 4.3e9: signed overflow, undefined
  behaviour (CERT INT32-C). The inputs come over I²C.
- The formula should be testable without the sensor. This datasheet revision has no worked example.

## Options

1. Copy the reference code into `bmp280.c` and record MISRA deviations.
2. A separate pure C module (no ESP-IDF headers) with shift helpers, and a wrapper with `esp_err_t` in the driver.
3. The datasheet's floating-point formula (appendix 8.1) in the firmware. The ESP32-C3 has no FPU.

For the int32 overflow: (a) document the analysis for this part only, (b) check the calibration range at init,
(c) use int64 intermediates.

## Decision

Option 2 with (c).

- `asr32()` / `asr64()` are floor divisions by 2^n that shift only unsigned values; `lsl64()` multiplies by 2^n.
- Temperature uses int64 intermediates. Where the int32 code does not overflow, the results are bit-identical.
  (a) holds for one part only; (b) was rejected because Bosch publishes no safe range and a limit would be invented.
- A pressure result that is not valid is returned as 0, which the wrapper reports as `ESP_ERR_INVALID_RESPONSE`.
  Corrupted data must not turn into a plausible but wrong value.
- The floating-point formula is the **verification reference** on the PC (`pc_tools/bmp280_crosscheck.py`): the same
  result from a different method.
- Outputs are integers: `temp_centi_c` (0.01 °C) and `press_q24_8_pa` (Pa, unsigned Q24.8).

## Consequences

- Verified on hardware 2026-12-03: 18/18 samples match the floating-point formula within 0.0039 °C and 0.86 Pa.
  Cost: Flash code +1174 B, static RAM +0 B.
- At the time of the decision the overflow and out-of-range paths were untested. They were covered afterwards by the
  QEMU unit tests (ADR-016) and the overflow guards (ADR-017).
- The `bmp280_comp_*` functions are public so that the tests can call them.
- Revisit if the code moves to another MCU (e.g. STM32F4 with an FPU) or the official Bosch API is adopted.
