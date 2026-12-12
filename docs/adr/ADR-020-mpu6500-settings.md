# ADR-020: MPU-6500 settings — ±8 g / ±1000 °/s, 41 Hz low-pass, 100 Hz sample rate

- **Status:** accepted
- **Date:** 2026-12-12
- **Implemented in:** `components/mpu6500/mpu6500.c` (`build_settings()`, `configure()`), `main/app_config.h`

## Context

Step 6 reads the IMU once per second. The long-term goal is continuous motion data in the style of rocket telemetry
(Level 2), so the settings should not have to change then. Clipped samples cannot be recovered; noise and zero offset
limit the resolution more than the step size does.

## Options

1. ±2 g / ±250 °/s: finest step size, clips during fast motion.
2. ±8 g / ±1000 °/s: step sizes 0.24 mg and 0.03 °/s, below the sensor noise (accel about 2.4 mg at 41 Hz, calculated
   from 300 µg/√Hz with a first-order filter).
3. ±16 g / ±2000 °/s: most headroom, half the resolution of option 2.

Low-pass filter (RM-MPU-6500A 4.5, 4.8): 92 Hz is above the 50 Hz Nyquist limit of 100 Hz sampling; 5–20 Hz is quieter,
but removes the motion of interest and adds delay (20–67 ms for the accelerometer).

## Decision

Option 2 as default, with the ranges selectable in `app_config.h` (option 3 for strong motion). Filter 41 Hz, the widest
setting below 50 Hz. Sample rate 100 Hz. These registers are written and read back at init, because an ESP32 reset does not
reset the sensor.

## Consequences

- One read per second still aliases: short motions between two reads are missed until Level 2 reads at 100 Hz.
- The filters add a delay of 5.9 ms (gyroscope) and 11.8 ms (accelerometer).
- The filter does not cut off sharply: vibration slightly above 50 Hz is only attenuated.
