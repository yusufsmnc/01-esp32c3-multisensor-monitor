# ADR-021: MPU-6500 — clear leftover registers at init, only read the accelerometer offsets

- **Status:** accepted
- **Date:** 2026-12-13
- **Implemented in:** `components/mpu6500/mpu6500.c` (`clear_leftovers()`, `log_accel_offsets()`)

## Context

An ESP32 reset does not reset the sensor. Offsets, FIFO and DMP settings written by an earlier firmware stay until the
sensor loses power. The sensor adds its offset registers to every sample, so an old value shifts all data without any
error (review R-01, `docs/reviews/2026-12-12-mpu6500-settings.md`).

## Options

1. Leave them: every user has to remember to remove power after running another firmware.
2. Device reset (`PWR_MGMT_1` bit 7): restores all registers. RM 4.34 gives a sequence with two waits of 100 ms, written
   for SPI; whether I2C needs all of it is not stated. It would delay every boot by up to 200 ms.
3. Write the affected registers explicitly and read them back.

## Decision

Option 3 for the gyroscope offsets (0x13–0x18), `FIFO_EN` (0x23) and `USER_CTRL` (0x6A): all become 0x00, their
documented reset value (RM-MPU-6500A 4.3, 4.11, 4.33). It matches how the other settings are handled (ADR-020).

The accelerometer offsets (0x77–0x7E) are only read and logged. RM 4.39 gives 0x00 as reset value, but
the board reads `x=0x110e y=0x15e4 z=0x223c`, unchanged after a power cycle (2026-12-13). The sensor therefore loads
them itself; most likely they are factory values, although the documents do not say so. They must not be overwritten.

## Consequences

- Init does 8 more register writes and 4 more reads.
- Old accelerometer offsets still stay until the sensor loses power; the boot log shows them, and
  the values above are the reference for this module.
- A later accelerometer calibration has to be applied in the firmware or added to these values, not replace them.
- A failed read of the accelerometer offsets aborts init like any other I2C error: a sensor that does not answer here
  is not expected to deliver good samples.
- Other registers (interrupts, wake-on-motion, I2C master) are not cleared. The driver does not use these functions.
