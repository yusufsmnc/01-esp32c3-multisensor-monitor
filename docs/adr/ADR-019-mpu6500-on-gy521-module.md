# ADR-019: GY-521 module carries an MPU-6500 — write the driver for the MPU-6500

- **Status:** accepted
- **Date:** 2026-12-12
- **Implemented in:** `components/mpu6500/`

## Context

The GY-521 module is labelled MPU-6050. The first driver version accepted only WHO_AM_I = 0x68 and rejected it on the
board with `unknown who_am_i=0x70`. A temporary diagnostic build compared the chip with the documents:

| Check | MPU-6050 (RM-MPU-6000A rev. 4.2) | MPU-6500 (RM-MPU-6500A rev. 2.1) | Measured |
|---|---|---|---|
| WHO_AM_I (0x75) | 0x68 | 0x70 | 0x70, 10 of 10 reads |
| `PWR_MGMT_1` (0x6B) after `DEVICE_RESET` | 0x40 (sleep) | 0x01 (awake) | 0x01 |
| Temperature from raw 1840–1936 | 42 °C | 26.5–26.8 °C | BMP280 next to it: 24.8 °C |

At rest the acceleration magnitude was 0.98 g, so the part works. The gyro Y axis showed about 8 °/s at rest.

## Options

1. Accept 0x70 in the MPU-6050 driver and change nothing else.
2. Write the driver for the MPU-6500 and reject everything else.
3. Support both chips in one driver.
4. Buy another module. It can carry the same chip.

## Decision

Option 2. Option 1 would run, but be wrong without an error message: the accelerometer filter has its own register
(`ACCEL_CONFIG2`, 0x1D), and the planned power-loss check (`PWR_MGMT_1` back to 0x40) would never trigger. Option 3
needs an MPU-6050 to test with, which is not available.

## Consequences

- Requirements SRS-MPU-001, 002, 003, 008 and 011 changed. Power loss is now detected from the settings block
  0x19–0x1D, which resets to 0x00.
- Ranges and sensitivities are the same on both chips, so the range choice stays.
- A genuine MPU-6050 is rejected with `ESP_ERR_NOT_SUPPORTED`.
- The evidence comes from register behaviour; the chip marking was not read.
