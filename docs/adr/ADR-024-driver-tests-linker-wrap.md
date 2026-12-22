# ADR-024: Driver tests — simulated I2C bus through the linker option `--wrap`

- **Status:** accepted
- **Date:** 2026-12-20
- **Implemented in:** `test/components/fake_i2c/`, `test/bmp280_driver_qemu/`, `test/mpu6500_driver_qemu/`,
  `test/components/fake_lcd/`, `test/lcd1602_driver_qemu/`

## Context

Several driver error paths are hard to produce on the board: a settings register that reads back a wrong value, a zero
calibration value, an error in one particular transfer. ADR-016 left them to board tests because QEMU has no simulated
sensor. Both sensor drivers call only four ESP-IDF functions: `i2c_master_bus_add_device()`,
`i2c_master_bus_rm_device()`, `i2c_master_transmit()` and `i2c_master_transmit_receive()`.

## Options

1. **Linker `--wrap`.** The linker redirects calls to these functions to `__wrap_<name>()` in the test app. The driver
   source stays unchanged.
2. **Bus interface with function pointers** in the driver configuration. Portable to other platforms, but it changes the
   interface of two drivers that are verified on the board, only for the tests.
3. **ESP-IDF CMock.** Generated mocks expect a fixed list of calls; a register map has to be built on top of it.

## Decision

Option 1. `fake_i2c` is a component used only by test apps. It simulates one device as a 256-byte register map, can make
a chosen transfer fail, can give a register a fixed value, and records writes and timeouts. It also counts calls with a
removed handle or a NULL buffer. Register addresses and expected values in the tests come from the datasheet, not from
the driver.

## Consequences

- The driver under test is compiled from the same source file as the firmware.
- `--wrap` works only for calls between object files. It cannot replace the `static` functions `read_regs()` and
  `write_reg()`; that is why the ESP-IDF functions are replaced.
- If a driver starts to use another `i2c_master_*` function, that call reaches the real ESP-IDF driver with a fake handle.
  The function must then be added to `fake_i2c`.
- Not simulated: electrical faults, real timeouts, sensor timing. These stay board tests (Step 8).
- The MPU-6500 driver tests use the same component. They added a log of all transfers (register, length, time) and a
  callback after each transfer, so that a test can change registers between two transfers.
- The LCD driver tests (2026-12-22) use the same method with a second component, `fake_lcd`. It replaces the GPIO, delay and
  time functions and decodes the pin changes like the display controller. Time is simulated there. ESP-IDF itself calls some
  of these functions, so outside a test they call the original.
- Moving the drivers to the STM32 (Level 3) needs a bus layer anyway; option 2 is considered again then.
