# ADR-013: BMP280 measurement mode — forced mode, oversampling x1/x1, IIR filter off

- **Status:** accepted
- **Date:** 2026-12-02
- **Implemented in:** `components/bmp280/bmp280.c` (`BMP280_CTRL_MEAS_INIT`, `BMP280_CONFIG_INIT`, `configure()`);
  starting a forced measurement follows in Step 5 task 3b

## Context

The application reads the sensors once per second (heartbeat period, 1000 ms). The BMP280 has three power modes
(datasheet BST-BMP280-DS001 rev. 1.26, section 3.6): sleep, forced (one measurement, then back to sleep) and normal
(continuous measurement with a standby time `t_sb`). Oversampling (`osrs_t`, `osrs_p`, tables 21–22) and the IIR
filter (section 3.3.3) trade noise against measurement time and current. The settings live in `ctrl_meas` (0xF4)
and `config` (0xF5). Datasheet 4.3.5: writes to `config` "may be ignored" in normal mode.

## Options

1. **Forced mode, x1/x1, filter off** (datasheet table 15, "weather monitoring"). The host starts each
   measurement, so the sample time is known and in step with the application; current between samples is the
   sleep current; no filter bit codes needed. Each read needs a wait for the conversion (max. 6.4 ms, table 13)
   with a timeout.
2. **Normal mode, x4/x1, IIR 4, `t_sb` 125 ms** (table 15, "elevator / floor change detection"). The sensor
   measures on its own (about 7.3 Hz); the host only reads. Simpler readout, lower noise, but data can be up to
   about 125 ms old and not in step with the application, and the filter bit codes are not listed in this
   datasheet revision (table 6 gives coefficients only).
3. **Normal mode, x1/x1, filter off, `t_sb` 1000 ms.** Simplest, but sampling is not synchronised with the
   1 s application period, so data can be up to about 1 s old.

## Decision

Option 1. `bmp280_init()` writes `ctrl_meas = 0x24` (osrs_t = 001, osrs_p = 001, mode = 00 sleep) and then
`config = 0x00` (t_sb unused in forced mode, filter off, I2C), and reads both registers back in one burst; a
mismatch fails init with `ESP_ERR_INVALID_RESPONSE` (write-verify: an ACK only proves a device took the bytes, not
that the register holds the value). `ctrl_meas` is written first because an ESP32 reset does not power-cycle the
sensor, so it can still be in normal mode from a previous firmware.

`config = 0x00` for "filter off" is the reset state (table 18); it is not taken from a code table.

## Consequences

- Each sample costs one mode write, a wait on `status.measuring` (0xF3 bit 3) with a timeout, and one burst read
  of 0xF7–0xFC (Step 5 task 3b). A sensor that never finishes must give a timeout error, not a hang.
- Pressure noise at x1 without filter is about 3.3 Pa RMS (table 8); enough for monitoring, not for altitude
  tracking. Revisit (option 2) if a later step needs floor-level altitude resolution.
- Verified on hardware 2026-12-02: `configured ctrl_meas=0x24 config=0x00` after a cold start and after a reset
  with the sensor left in normal mode (`ctrl_meas=0x27`, `config=0xc0`, temporary test build). In that test a
  `config` write in normal mode (`t_sb` 1000 ms) was **accepted**, so the "may be ignored" case was not observed;
  writing `ctrl_meas` first is kept as a defensive order. A write during an active conversion was not tested.
