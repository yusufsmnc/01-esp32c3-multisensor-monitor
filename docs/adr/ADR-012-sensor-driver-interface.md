# ADR-012: Sensor driver interface — configuration passed in by the application

- **Status:** accepted
- **Date:** 2026-11-30
- **Implemented in:** `components/bmp280/` (`bmp280_config_t`, `bmp280_init()`), `main/app_i2c.c` (`app_i2c_get_bus()`),
  `main/main.c`, `main/app_config.h`

## Context

Step 5 adds the first sensor driver (BMP280, `components/bmp280/`); the MPU-6050 driver (Step 6) will follow the
same pattern. The I²C bus is owned by `main/app_i2c.c`, and pins, addresses and timing live in `main/app_config.h`.
The question is how a driver gets the bus handle and its address, and how bus access is isolated so that the driver
can later be tested on the host.

## Options

1. **The driver includes `app_config.h` and `app_i2c.h` directly.** Simple, but the component depends on the
   application (wrong direction); a second instance, reuse in another project or a host test is not possible.
2. **Configuration struct** (chosen): the application fills `bmp280_config_t {bus, addr, scl_speed_hz, timeout_ms}`;
   the driver only knows the ESP-IDF `driver/i2c_master.h` API. All bus traffic goes through one static function,
   `read_regs()`.
3. **Full bus abstraction:** a `bus_ops {read, write, ctx}` struct of function pointers. Easiest to mock, but more
   code than one target and one task (chip ID check) need today.

## Decision

Option 2. `app_i2c_get_bus()` returns the bus handle (NULL if `app_i2c_init()` failed); `main.c` fills the
configuration from `app_config.h`; the driver instance is a `static bmp280_t` (no heap in project code). Bus access is
kept in `read_regs()` (and a future `write_regs()`), so moving to option 3 when host unit tests arrive touches only
that seam.

## Consequences

- The driver is independent of the application; the same code works for a second BMP280 at 0x77.
- The driver still uses ESP-IDF types (`i2c_master_bus_handle_t`), so it cannot run on the STM32 as is; revisit
  (option 3) if a driver has to be shared across platforms in Level 3.
- `i2c_master_bus_add_device()` allocates at init; covered by deviation DEV-003 (`docs/deviations.md`).
- On any init error the device is removed from the bus (`i2c_master_bus_rm_device()`), so no half-initialised handle
  is left behind; a failed removal is logged as a warning and the original error is returned.
- Revisit when host unit tests are added or a second platform needs the same driver.
- Verified on hardware 2026-12-02: chip ID 0x58 read at 0x76; with SDA disconnected the read fails with
  `ESP_ERR_INVALID_RESPONSE` (NACK), the device is removed and the main loop keeps running.
