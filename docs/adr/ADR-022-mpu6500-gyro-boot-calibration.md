# ADR-022: MPU-6500 — gyroscope zero calibration at boot, in software

- **Status:** accepted
- **Date:** 2026-12-13
- **Implemented in:** `components/mpu6500/mpu6500_calib.c`, `mpu6500_calibrate_gyro()`, `mpu_calibrate()` in `main/main.c`

## Context

With the board at rest the Y axis reads 8.2 °/s (PS-MPU-6500A 3.1: ±5 °/s typical). The offset depends on the module and
on temperature, so it cannot be a constant in the code.

## Options

1. Write the offset to the sensor's own offset registers (0x13–0x18).
2. Keep the offset in software and subtract it from every sample.

## Decision

Option 2. ADR-021 clears the sensor's offset registers at init. With the offset in software the raw counts in the log stay
uncorrected and the result can be recomputed on a PC.

- 100 samples at 100 Hz.
- Limits derived from 92 samples at rest: spread 1 °/s (largest measured 0.46 °/s), offset 20 °/s (measured 8.2 °/s, plus
  margin for the temperature drift of 0.24 °/s per °C).
- A rejected calibration or an I2C error is repeated, at most 5 attempts in total. If none succeeds, the offset stays 0,
  samples are marked `calibrated=0` and the system keeps running.
- The limits were not raised after a rejection: a wrong average taken while the board moves must not be accepted.

## Consequences

- Boot takes 1.05 s longer per attempt, at most about 5.3 s. The button is not sampled during this time.
- Temperature drift is not corrected. A slow constant rotation and a frozen sensor output are not detected.
- 3 cold starts needed 3, 4 and 3 of the 5 attempts (calculated from the time of the first heartbeat), so the margin is
  small. To be reviewed if a cold start ends with `calibrated=0`.
- Calibration while running, for example after a power loss of the sensor (SRS-MPU-011), is left to the system mode state
  machine of Step 8.
