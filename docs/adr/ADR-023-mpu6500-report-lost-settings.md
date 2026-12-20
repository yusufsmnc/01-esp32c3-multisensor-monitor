# ADR-023: MPU-6500 — the driver only reports lost settings

- **Status:** accepted
- **Date:** 2026-12-20
- **Implemented in:** `check_settings()`, `settings_match()` and `mpu6500_read_raw()` in `components/mpu6500/mpu6500.c`

## Context

If only the sensor loses power and comes back, the settings registers 0x19–0x1D read 0x00. The sensor is awake and
delivers data that looks plausible but has the wrong scale (SRS-MPU-011).

## Options

1. The driver initialises and calibrates the sensor again by itself.
2. The driver rejects the sample; the system mode state machine (Step 8) decides about recovery.

## Decision

Option 2. The calibration needs the board at rest and blocks for about 1 s per attempt, so a read function must not start
it on its own. The settings are read **after** the data, so that a power loss between the two transfers is detected too.

## Consequences

- One more I2C read per sample.
- After a power loss of the sensor every read is rejected until the ESP32 is reset, with two warnings per second
  (DEV-004).
- Precondition for Step 8: the driver needs a way to detach and initialise again. Today a second `mpu6500_init()` leaks
  the I2C device object.
