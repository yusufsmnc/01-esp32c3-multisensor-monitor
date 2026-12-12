# ADR-014: BMP280 forced measurement — separate start and poll, freshness from the mode bits

- **Status:** accepted
- **Date:** 2026-12-02
- **Implemented in:** `components/bmp280/bmp280.c` (`bmp280_start_measurement()`, `bmp280_read_raw()`),
  `main/main.c` (`bmp_start()`, `bmp_poll()`)

## Context

- A forced measurement with x1/x1 oversampling (ADR-013) takes at most 6.4 ms (datasheet BST-BMP280-DS001
  rev. 1.26, table 13). With `CONFIG_FREERTOS_HZ=100` the tick is 10 ms: `pdMS_TO_TICKS(7)` is 0 and `vTaskDelay(1)`
  waits anything from 0 to 10 ms, so a short exact wait is not available.
- The main loop samples the button every 10 ms for the debounce. Blocking inside the driver would shift that.
- The independent review (`docs/reviews/2026-12-02-bmp280-raw-read.md`, R-01/R-02) showed that two obvious
  "result ready" checks are wrong: 0x80000 is also a valid x1 result (21.33 °C with this part's calibration), and
  `measuring == 0` is also true before the conversion has started. A timeout counted in loops is meaningless if
  `vTaskDelayUntil` overruns.

## Options

1. **Separate start and poll.** `bmp280_start_measurement()` returns at once; `bmp280_read_raw()` returns
   `ESP_ERR_NOT_FINISHED` until the result is there. The caller decides how long to wait.
2. **One blocking call.** Trigger, `vTaskDelay(2)`, bounded polling. Simpler API, but the loop stops for 10–20 ms.

## Decision

Option 1.

- **Freshness:** `status` (0xF3) and `ctrl_meas` (0xF4) are read in one burst. The measurement is done when the mode
  bits are 00 (the driver wrote "forced", the sensor clears it when it returns to sleep, datasheet 3.6.2) **and**
  `measuring` is 0. If the oversampling fields are no longer x1/x1, the sensor was reset or the bus returned garbage:
  `ESP_ERR_INVALID_RESPONSE`. There is no check for the value 0x80000.
- **Application:** the heartbeat starts the measurement and every 10 ms loop polls it. The timeout
  `APP_BMP280_READ_TIMEOUT_US` (30 ms) is compared with the elapsed time, not with a loop count.

## Consequences

- Verified on hardware 2026-12-02: 8/8 samples finished at the first poll (`tries=1`), 11.13–11.18 ms from start to
  result, so the mode bits do read back 00 after a forced conversion.
- Not tested: the timeout path and a disconnect between start and read.
- The measurement state lives in flags in `main.c`: temporary deviation DEV-004, closed by the state machine of Step 8.
