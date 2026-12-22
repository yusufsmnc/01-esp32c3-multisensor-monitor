# ESP32-C3 Multi-Sensor Monitor

[![Build](https://github.com/yusufsmnc/01-esp32c3-multisensor-monitor/actions/workflows/build.yml/badge.svg)](https://github.com/yusufsmnc/01-esp32c3-multisensor-monitor/actions/workflows/build.yml)
[![Static analysis](https://github.com/yusufsmnc/01-esp32c3-multisensor-monitor/actions/workflows/static-analysis.yml/badge.svg)](https://github.com/yusufsmnc/01-esp32c3-multisensor-monitor/actions/workflows/static-analysis.yml)
[![Format](https://github.com/yusufsmnc/01-esp32c3-multisensor-monitor/actions/workflows/format.yml/badge.svg)](https://github.com/yusufsmnc/01-esp32c3-multisensor-monitor/actions/workflows/format.yml)

Level 1 of an embedded portfolio: an ESP32-C3 firmware that reads environmental and motion sensors
over I²C, shows selected values on a character LCD, and handles sensor loss through an explicit
system mode state machine. Written with ESP-IDF (no Arduino layer), checked in CI with warnings as
errors, Cppcheck with the MISRA C:2012 addon, and clang-format.

> **Status: work in progress (Steps 0–6 of 10 done).** This README lists only what is implemented and
> tested. Planned items are marked as such.

## Goal

- Read temperature/pressure (BMP280) and acceleration/angular rate (MPU-6500) over I²C.
- Display selected values on a 16x2 HD44780 LCD.
- Detect a disconnected sensor, keep running in a degraded mode, and recover
  (INIT / OPERATIONAL / DEGRADED / FAULT).
- Measure and report RAM/flash usage, loop timing and error rates.

## Progress

| Step | Content | Status |
|---|---|---|
| 0–1 | Toolchain check, boot banner, 1 s heartbeat over USB-Serial/JTAG | Done, tested on board |
| 2 | On-board LED + BOOT button with debounce | Done, tested on board |
| 3 | Log format standard and readable error codes | Done, tested on board (incl. error path) |
| 4 | I²C bus scan | Done, tested on board (incl. error paths) |
| 5 | BMP280 driver (temperature, pressure) | Done, tested on board; untested error paths are listed under Known issues and in [docs/SRS.md](docs/SRS.md) |
| 6 | MPU-6500 driver (acceleration, angular rate, gyroscope zero calibration) | Done, tested on board; untested error paths are listed in [docs/SRS.md](docs/SRS.md) |
| 7 | LCD (HD44780, 4-bit parallel) | In progress: page 1 (temperature, pressure, sensor states) works on the board, page 2 (acceleration, angular rate) follows |
| 8 | Sensor-loss handling + system mode state machine | Planned |
| 9 | Driver / app / config separation | Planned |
| 10 | RAM / flash / timing measurements | Planned |

## Hardware

| Part | Notes | Status |
|---|---|---|
| ESP32-C3 SuperMini (ESP32-C3FN4, rev v0.4, 4 MB flash) | Console on internal USB-Serial/JTAG | In use |
| BMP280 module | Temperature + pressure (no humidity) | Connected, I²C 0x76, chip ID 0x58, calibration readout, settings write-verify, raw forced-mode readout and compensated °C/hPa verified |
| GY-521 module, labelled MPU-6050 | 3-axis accelerometer + gyroscope. The chip is an **MPU-6500**: WHO_AM_I reads 0x70 instead of 0x68 ([ADR-019](docs/adr/ADR-019-mpu6500-on-gy521-module.md)) | Connected, I²C 0x68 |
| 16x2 HD44780 LCD | 4-bit parallel, RW tied to GND, 10 kΩ contrast pot, 5 V supply | Connected, page 1 visible |

### Pin assignment

| Function | GPIO | Active level | Verified on board |
|---|---|---|---|
| Status LED (on-board, blue) | GPIO8 | LOW = on | Yes |
| BOOT button (on-board) | GPIO9 | LOW = pressed | Yes |
| I²C SDA / SCL | GPIO6 / GPIO7 | — | Yes: scan finds 0x68 (MPU-6500) and 0x76 (BMP280) |
| LCD RS, E, D4–D7 | GPIO10, GPIO5, GPIO4, GPIO3, GPIO1, GPIO0 | — | Yes: test text visible |

GPIO8/9 are strapping pins; why they are still safe to use here is explained in
[docs/hardware.md](docs/hardware.md).

## Architecture (current)

```mermaid
flowchart LR
    main["main.c<br/>10 ms loop, 1 s heartbeat"] --> led["app_led<br/>GPIO8 output"]
    main --> btn["app_button<br/>GPIO9 input, debounce"]
    main --> i2c["app_i2c<br/>I²C master GPIO6/7, boot scan"]
    main --> log["ESP_LOGx<br/>USB-Serial/JTAG console"]
    main --> bmp["components/bmp280<br/>driver (I²C) + compensate (pure C)"]
    main --> mpu["components/mpu6500<br/>driver (I²C): identity, settings, raw data,<br/>unit conversion, gyro calibration"]
    main --> lcd["components/lcd1602<br/>16x2 display, 4-bit GPIO, write-only"]
    main --> page["components/lcd_page<br/>text of the LCD pages (pure C)"]
    bmp -.->|bus handle| i2c
    mpu -.->|bus handle| i2c
    cfg["app_config.h<br/>pins, periods"] -.-> main
    cfg -.-> led
    cfg -.-> btn
    cfg -.-> i2c
```

A single task polls the button every 10 ms instead of using a GPIO interrupt: debounce needs a time
base anyway, and polling keeps all logic in one task with no shared state
([docs/hardware.md](docs/hardware.md#button-sampling-and-debounce)).

Tasks (application only; ESP-IDF system tasks not listed):

| Task | Period | Priority | Stack | Rationale |
|---|---|---|---|---|
| `main` (`app_main`) | 10 ms loop (`vTaskDelayUntil`), heartbeat every 1 s | 1 (`ESP_TASK_MAIN_PRIO`, IDF default) | 4096 B (`CONFIG_ESP_MAIN_TASK_STACK_SIZE` 3584 + 512 IDF extra) | Only application task; button debounce and heartbeat are cheap and need no real-time priority. Stack is the IDF default; minimum free stack is logged as `stack_free_min_bytes` in every heartbeat. |

## Toolchain

- ESP-IDF **v6.1.1** (the same version is pinned in CI via the `espressif/idf:v6.1.1` container)
- Target `esp32c3`, C as supported by ESP-IDF
- clang-format 18.1.8, Cppcheck 2.13.0 + MISRA addon (CI)

## Build, flash, monitor

From an ESP-IDF v6.1.1 terminal:

```sh
idf.py build                # target esp32c3 comes from sdkconfig.defaults
idf.py -p <PORT> flash
idf.py -p <PORT> monitor    # exit: Ctrl+]
```

If flashing fails to connect: hold BOOT, press RESET, release BOOT, then flash. If the board stays
in download mode afterwards (`boot:0x5 (DOWNLOAD...)`), press RESET once.

`sdkconfig` is generated from [`sdkconfig.defaults`](sdkconfig.defaults) and is not committed. After
changing `sdkconfig.defaults`, delete `sdkconfig` and rebuild.

## Log output

Format: `TAG: event: detail key=value (err=NAME/0xHEX)` — rules and the full list of log lines are
in [docs/logging.md](docs/logging.md).

```
I (1234) led: init: gpio=8 active_level=0
E (1234) led: init: gpio config failed (err=ESP_ERR_INVALID_ARG/0x102)
```

(The second line is from a deliberate test build with an invalid LED pin; timestamps are illustrative.)

## Tests and results

| Test | Result |
|---|---|
| LED follows heartbeat log (`led=on` ↔ LED lit) | Pass (on board) |
| 10 fast button presses → 10 press events, one `pressed`/`released` per press | Pass (on board) |
| Long press reports hold time | Pass (`held_ms=1670`) |
| Button held through reset, released after boot → `held_ms=unknown`; next press reports its real hold time | Pass (on board, `held_ms=160`) |
| Invalid LED GPIO (temporary test build) → error logged with name and code, system keeps running | Pass (on board) |
| I²C scan at boot → `found addr=0x68`, `found addr=0x76`, `done found=2` | Pass (on board) |
| BMP280 SDA wire removed → only 0x68 found (`found=1`), heartbeat continues | Pass (on board) |
| BMP280 driver init → `bmp280: init: chip_id=0x58 addr=0x76` | Pass (on board) |
| BMP280 SDA wire removed → `init: chip id read failed addr=0x76 (err=ESP_ERR_INVALID_RESPONSE/0x108)`, device removed from the bus, heartbeat continues | Pass (on board) |
| BMP280 calibration readout → `calib t1=28500 t2=26201 t3=50`, `calib p1=36753 p2=-10581 … p9=6000`: `dig_T1`/`dig_P1` non-zero, negative values decoded with correct sign; register layout checked against datasheet table 17. Confirmed by task 3c: compensation with these values gives plausible °C/hPa and matches the datasheet's floating-point formula | Pass (on board) |
| BMP280 settings (ADR-013) → `configured ctrl_meas=0x24 config=0x00 mode=sleep` (values read back and compared) | Pass (on board) |
| BMP280 forced measurement, started with the heartbeat and read in the next 10 ms loop → `raw adc_t=536416 adc_p=397904 tries=1 wait_us=11073`: done at the first read in every sample (`tries=1`), values in 20-bit range, all multiples of 16 as expected for x1 oversampling (16-bit resolution). Re-tested after the review fixes (R-01/R-02): `raw adc_t=533904 adc_p=397344 tries=1 wait_us=11182`, 8/8 samples `tries=1`, wait 11.13–11.18 ms, so the ctrl_meas mode bits do read back 00 (sleep) after a forced conversion | Pass (on board) |
| BMP280 SDA wire removed while running (twice, several seconds each) → `bmp280: start failed (err=ESP_ERR_INVALID_RESPONSE/0x108)` once per second, heartbeat continues; after reconnecting, `raw …` lines resume without re-init | Pass (on board) |
| Sensor left in normal mode by a previous firmware (`ctrl_meas=0x27 config=0xc0`, temporary test build) → after ESP32 reset `configured ctrl_meas=0x24 config=0x00` | Pass (on board) |
| Settings read back differently → `init: configure failed (err=ESP_ERR_INVALID_RESPONSE)`; `config` write during an active conversion | Read-back: pass (QEMU, simulated I²C bus), not tried on the board. `config` write during a conversion: not tested |
| Calibration read fails after a good chip ID, or `dig_T1`/`dig_P1` = 0 | Pass (QEMU, simulated I²C bus); not tried on the board |
| BMP280 compensation (task 3c) → `sample temp_centi_c=2393 press_pa=89304 adc_t=532592 adc_p=397264`: recomputed from the same raw values and calibration with the datasheet's floating-point formula (appendix 8.1) by `pc_tools/bmp280_crosscheck.py`: 18/18 samples within ±0.02 °C / ±2 Pa (max. difference 0.0039 °C, 0.86 Pa). Absolute pressure 893 hPa is plausible for the location (Kayseri, about 1050 m: ~893 hPa in the ISA standard atmosphere); not compared with a reference instrument | Pass (on board) |
| SDA shorted to GND (stuck bus) → `probe failed addr=0x08 (err=ESP_ERR_TIMEOUT/0x107)` after the 50 ms probe timeout, scan stops, heartbeat continues | Pass (on board) |
| Release 0.4.0 (2026-12-12) → `boot: fw=0.4.0`, scan `found=2`, BMP280 init and settings read-back OK; 5 samples at 24.19–24.21 °C / 892.6–892.7 hPa, all `tries=1`, within 0.0040 °C / 0.90 Pa of the datasheet's floating-point formula; `stack_free_min_bytes=3212` | Pass (on board) |
| MPU-6500 identity check → `mpu6500: init: who_am_i=0x70 addr=0x68` (2026-12-12). The first version expected an MPU-6050 (0x68) and rejected the chip: `unknown who_am_i=0x70 … (err=ESP_ERR_NOT_SUPPORTED/0x106)`; see ADR-019 | Pass (on board) |
| MPU-6500 SDA wire removed at boot → `init: who_am_i read failed addr=0x68 (err=ESP_ERR_INVALID_RESPONSE/0x108)`, BMP280 samples and heartbeat continue | Pass (on board, build before the rename to `mpu6500`, same code path) |
| MPU-6500 settings (ADR-020): build with ±16 g / ±2000 °/s → `gyro_config=0x18 accel_config=0x18 match=1`; then the default build without a power cycle → `gyro_config=0x10 accel_config=0x10 match=1`, so settings left by an earlier firmware are replaced (2026-12-12, build before the review fixes). Default build after the fixes: `gyro_config=0x10 accel_config=0x10 match=1` (2026-12-13) | Pass (on board) |
| MPU-6500 leftover registers (ADR-021): temporary test build leaves `user_ctrl=0x40 fifo_en=0x08` and gyro offsets `0x0101`; the normal build without a power cycle → `cleared user_ctrl=0x00 fifo_en=0x00 gyro_offset_x=0x0000 … match=1` (2026-12-13) | Pass (on board) |
| MPU-6500 accelerometer offset registers → `x=0x110e y=0x15e4 z=0x223c`, identical after a power cycle (2026-12-13): not the documented 0x00, so never written | Pass (on board) |
| MPU-6500 raw readout at ±8 g / ±1000 °/s (1 g = 4096 counts): at rest `accel_z` 4010…4042, x/y within ±110; turned over `accel_z=-4169`; gyro values grow when the board is moved (2026-12-13) | Pass (on board) |
| MPU-6500 unit conversion at ±8 g / ±1000 °/s, board turned by hand: `accel_x_mg` -993…-1016, `accel_y_mg=-994`, `accel_z_mg` -1036…-1041 and 959…966 on the vertical axis (+X and +Y up not tried). All 84 logged values of 14 samples equal the values recomputed from the raw counts by `pc_tools/mpu6500_crosscheck.py` (2026-12-13) | Pass (on board) |
| MPU-6500 gyroscope calibration, board at rest → `calib: done offset_x=-101 offset_y=270 offset_z=-10`; 4 boots after a reset agree within 2 counts. The Y axis read 8.2 °/s before; afterwards all 22 samples are within ±0.12 °/s on every axis. All 132 values match `pc_tools/mpu6500_crosscheck.py` (2026-12-13) | Pass (on board) |
| MPU-6500 gyroscope calibration, board moved by hand for 8 s → 5 × `calib: rejected … (err=ESP_FAIL/0xffffffff)`, `not calibrated attempts=5`, samples continue with `calibrated=0` (2026-12-13) | Pass (on board) |
| MPU-6500 gyroscope calibration, board moved and then put down → 4 × `calib: rejected`, the 5th attempt succeeds: `calib: done offset_x=-101 offset_y=271 offset_z=-15`, `calibrated=1` (2026-12-13). The Z offset differs by 5 counts (0.15 °/s) from the boots at rest | Pass (on board) |
| MPU-6500 SDA wire removed during the calibration → `calib: read failed samples=79 (err=ESP_ERR_INVALID_RESPONSE/0x108)`, `not calibrated attempts=5`; BMP280 samples and heartbeat continue, and after reconnecting the samples return with `calibrated=0` (2026-12-13). Without a connection an attempt takes only 60 ms, so the repetition covers short disturbances, not a wire that is reconnected later | Pass (on board) |
| Cold start, USB unplugged for 5 s and replugged, 3 times → samples with `calibrated=1` each time, at rest within ±0.24 °/s. Calculated offsets: X -102…-103, Y 270, Z -8…-9 counts. The time of the first heartbeat shows that 3, 4 and 3 of the 5 attempts were needed; the boot log was not captured, because the USB console connects later (2026-12-13) | Pass (on board) |
| MPU-6500 SDA wire removed while running → `mpu6500: read failed (err=ESP_ERR_INVALID_RESPONSE/0x108)` once per second, BMP280 samples and heartbeat continue; after reconnecting the readings resume without re-init | Pass (on board) |
| MPU-6500 3V3 wire removed and restored while running → `read failed` while disconnected, then `read: settings lost smplrt_div=0x00 config=0x00 gyro_config=0x00 accel_config=0x00 accel_config2=0x00` for 30 of 30 logged reads and no sample; BMP280 samples and heartbeat continue. After a reset `match=1`, `calibrated=1` (2026-12-20) | Pass (on board) |
| Release 0.5.0 (2026-12-20) → `boot: fw=0.5.0`, scan `found=2`, both sensors initialised with settings read-back OK, gyroscope calibrated at the first attempt (`offset_x=-103 offset_y=274 offset_z=-9`). 12 samples of each sensor at rest: `accel_z_mg` 978…983, angular rate within ±0.40 °/s (Z; X ±0.27, Y ±0.12), 24.72–24.76 °C / 903.7–903.8 hPa, all `tries=1`. All 72 MPU-6500 values match `pc_tools/mpu6500_crosscheck.py`; BMP280 within 0.0041 °C / 0.99 Pa of the datasheet's floating-point formula; `stack_free_min_bytes=3148` | Pass (on board) |
| LCD (2026-12-22, build before the review fixes, both sensors disconnected) → `lcd1602: init: sent rs=10 e=5 d4=4 d5=3 d6=1 d7=0`, both text lines correct; 43 heartbeats 1000 ms apart; `stack_free_min_bytes=2912`, the same as without the LCD code in this setup | Pass |
| LCD: 5 resets with the display still powered; 3 cold starts (USB unplugged and replugged) (2026-12-22, same build, sensors disconnected) → text correct each time | Pass |
| LCD with both sensors connected (2026-12-22, build after the review fixes) → LCD text correct, scan `found=2`, both sensors initialised, gyroscope calibrated, all samples without an error, `stack_free_min_bytes=3148` as in 0.5.0 | Pass |
| LCD: RESET pressed while a temporary build writes to the display without a pause (2026-12-22) → 10 of 10 restarts show a new random number and the second line correctly | Pass |
| LCD page 1 (2026-12-22): dashes at boot, then the values of the log; `lcd_us` 2466 to 2501 µs per update (limit 5000 µs); `stack_free_min_bytes=3148` as before | Pass |
| LCD page 1: SDA of one sensor pulled while running (2026-12-22) → `ERR` for this sensor, dashes instead of the BMP280 values, the other sensor continues; `OK` again after reconnecting | Pass (both sensors) |
| LCD init error (2026-12-22, temporary build with RS = GPIO30) → one `lcd1602: init: failed` line, heartbeat and both sensors continue | Pass |
| Sensor power-up wait: bus scan 120 ms after `i2c: init` (log timestamps) | Pass after a reset; after a cold start the sensor works (3 times, row above), timing not captured |
| CI gates: deliberate formatting / MISRA violation fails the matching check | Pass |

### Unit tests (QEMU, no board needed)

Six separate ESP-IDF apps with Unity tests. `test/bmp280_driver_qemu/` and `test/mpu6500_driver_qemu/` test the two sensor drivers on a simulated I²C bus, `test/lcd1602_driver_qemu/` tests the LCD driver on a simulated display, `test/lcd_page_qemu/` the text shown on it. `test/mpu6500_convert_qemu/` tests the MPU-6500 decoding, unit
conversion and gyroscope calibration (results at the end of this section). `test/bmp280_compensate_qemu/` tests the pure-C compensation
(`components/bmp280/bmp280_compensate.c`). It builds the firmware's own `bmp280` component with the same RISC-V
toolchain and runs in Espressif's QEMU `esp32c3` machine (ADR-016, `docs/adr/`). Its console is UART0, because QEMU
does not show the firmware's USB-Serial/JTAG console.

```sh
cd test/bmp280_compensate_qemu
idf.py qemu          # quit: Ctrl+A, then X
```

Expected values are the datasheet integer formula (3.11.3) evaluated in Python with unbounded integers, not values
copied from the firmware.

| Test | Result |
|---|---|
| Board sample (`adc_t=533904 adc_p=397344`, board calibration) → `t_fine=124599`, 24.34 °C, Q24.8 `22873965` (89 351.43 Pa); the double formula (appendix 8.1) gives 24.336 °C / 89 351.46 Pa | Pass (QEMU) |
| Raw temperature at both range ends (0, 0xFFFFF) | Pass (QEMU) |
| Calibration that overflows the datasheet's int32 temperature code (`dig_T1=0`, `dig_T2=dig_T3=32767`, `adc_t=0xFFFFF`: products up to 4 294 836 225) → exact result with int64 intermediates | Pass (QEMU) |
| Pressure at `adc_p=0` (largest value, still fits `uint32_t`) | Pass (QEMU) |
| Pressure result negative (`adc_p=0xFFFFF`) → 0, not a wrapped value | Pass (QEMU) |
| `dig_P1=0` (zero divisor) → 0 | Pass (QEMU) |
| Pressure overflow guards (ADR-017): `((1<<47)+var1)*dig_P1` overflow, `(...)*3125` overflow, quotient `|p| >= 2^37` → 0 each | Pass (QEMU) |

Result 2026-12-03: `9 Tests 0 Failures 0 Ignored`. The pressure result is proven to stay below `UINT32_MAX` at compile time (`_Static_assert`). Not run in CI yet; coverage not measured. Board-level checks of
the same code use `pc_tools/bmp280_crosscheck.py` (usage in the script header).

`test/bmp280_driver_qemu/` (`bmp280.c`) is run the same way. The linker replaces the four ESP-IDF I²C functions the driver
calls with a simulated register-based device (`test/components/fake_i2c/`, [ADR-024](docs/adr/ADR-024-driver-tests-linker-wrap.md)),
so the driver source is the one the firmware uses. Electrical faults and real timeouts are not simulated.

| Test | Result |
|---|---|
| Init: device address, address length, ACK check and clock, all 12 calibration values, sleep mode written before `config` | Pass (QEMU) |
| Init rejects chip IDs 0x60, 0x00, 0xFF; `dig_T1` or `dig_P1` = 0; a read-back mismatch of each settings register; a BME280 is named in the log | Pass (QEMU) |
| Bus error in each of the 5 init transfers: code passed on, device removed, init works again afterwards. Adding the device fails: no transfer, no handle. Removing it fails: logged, first error returned, the device stays attached | Pass (QEMU) |
| NULL arguments and calls without init are rejected without bus traffic; an old handle in the instance is cleared | Pass (QEMU) |
| `bmp280_read_raw()`: pressure and temperature in one burst; conversion running, lost settings and bus errors leave the output unchanged | Pass (QEMU) |
| `bmp280_compensate()`: an invalid pressure becomes `ESP_ERR_INVALID_RESPONSE` | Pass (QEMU) |
| Every transfer gets the caller's timeout (checked after every test) | Pass (QEMU) |

Result 2026-12-20: `16 Tests 0 Failures 0 Ignored`. 25 errors were built into a copy of the driver one at a time; each made
at least one test fail. Nine of them come from the independent review and passed the first version of the tests unnoticed
([list](docs/reviews/2026-12-20-bmp280-driver-tests.md)). This shows that these 25 errors are found, not that every error is.
Not run in CI; coverage not measured.

`test/mpu6500_driver_qemu/` (`mpu6500.c`) uses the same simulated bus. Every register starts with the value 0xA5, as if an
earlier firmware had left it, so a missing write is noticed.

| Test | Result |
|---|---|
| Init: device address, address length, ACK check and clock; exactly the 15 intended registers are written, power management first, accelerometer offsets never; all four codes of both ranges, and conversion with the same ranges; accelerometer offset registers logged | Pass (QEMU) |
| Init rejects WHO_AM_I 0x68 (MPU-6050), 0x71, 0x00, 0xFF without writing to the device; unknown ranges without using the bus; a read-back mismatch of each of the 15 registers | Pass (QEMU) |
| Bus error in each of the 22 init transfers: code passed on, failing step logged, device removed, init works again afterwards. Adding the device fails: no transfer, no handle. Removing it fails: logged, first error returned, the device stays attached | Pass (QEMU) |
| NULL arguments and calls without init are rejected without bus traffic; an old handle and an old gyroscope offset in the instance are cleared | Pass (QEMU) |
| `mpu6500_read_raw()`: all axes in one burst, lost settings (each register alone, also when they are lost between the two transfers) and bus errors leave the output unchanged | Pass (QEMU) |
| `mpu6500_calibrate_gyro()`: time of the first sample and between samples, 260 samples, average over changing samples; movement in the last sample, too large an offset, a bus error and lost settings keep the stored offsets | Pass (QEMU) |
| Every transfer gets the caller's timeout (checked after every test) | Pass (QEMU) |

Result 2026-12-20: `20 Tests 0 Failures 0 Ignored`. 57 errors were built into a copy of the driver one at a time; 56 made
at least one test fail. Eleven of them come from the independent review and passed the first version of the tests unnoticed
([list](docs/reviews/2026-12-20-mpu6500-driver-tests.md), also the one not detected, which does not change the result for
the caller). This shows that these 56 errors are found, not that every error is.
Not run in CI; coverage not measured.

`test/lcd1602_driver_qemu/` (`lcd1602.c`) replaces the GPIO, delay and time functions with a simulated HD44780 controller
(`test/components/fake_lcd/`): 8-bit or 4-bit interface, half received bytes, display memory and execution times at the
slowest permitted oscillator. Time is simulated. Signal levels and the real pulse width are not.

| Test | Result |
|---|---|
| Init: every nibble of the datasheet sequence and its waits; works from 8-bit mode, 4-bit mode and after each of the 16 possible half bytes; first instruction not before 40 ms, no wait if that time has passed | Pass (QEMU) |
| ESP32 halted after every single GPIO call of init and of a write, then reset with the display still powered: init and text correct afterwards | Pass (QEMU) |
| Write: all 32 positions, the other characters stay, character codes 1 to 255 unchanged | Pass (QEMU) |
| NULL, positions and text outside the display, missing init, invalid and repeated pins are rejected without a GPIO call | Pass (QEMU) |
| Error in each GPIO call: code passed on, nothing sent afterwards; after a failed init or write, writes are rejected until the next init, which works | Pass (QEMU) |
| Setup, hold and E times and the execution time of every instruction (checked after every test); upper limits for the duration of init and of a full line | Pass (QEMU) |

Result 2026-12-22: `16 Tests 0 Failures 0 Ignored`. 69 errors were built into a copy of the driver one at a time; 66 made at
least one test fail and 3 (removed NULL checks) crashed the test app. This shows that these 69 errors are found, not that
every error is. Not covered: interrupts disabled for too long. The independent review found two errors in the driver that the
first version of the tests missed ([list](docs/reviews/2026-12-22-lcd1602-driver.md)). Not run in CI; coverage not measured.

`test/lcd_page_qemu/` (`lcd_page.c`) checks the text of page 1: all nine pairs of sensor states, dashes instead of old values,
rounding, values that do not fit, and every 0.01 °C and every Pa of the BMP280 range.
Result 2026-12-22: `11 Tests 0 Failures 0 Ignored`. 31 errors were built into a copy of the code one at a time; 29 made at
least one test fail and 2 (removed NULL checks) crashed the test app. Not covered: numbers without a decimal point, which only page 2 will use, and the
error branches in `main.c` ([review](docs/reviews/2026-12-22-lcd-page1.md)). Not run in CI; coverage not measured.

`test/mpu6500_convert_qemu/` (`mpu6500_convert.c` and `mpu6500_calib.c`) is run the same way. Expected conversion values come from
exact fractions computed in Python with the sensitivities of PS-MPU-6500A.

| Test | Result |
|---|---|
| Decoding of 0x0000, 0x7FFF, 0x8000, 0xFFFF, byte order, temperature bytes skipped | Pass (QEMU) |
| Zero, both range ends and rounding up and down in all four accelerometer and gyroscope ranges; exact ties for the accelerometer (the gyroscope has none) | Pass (QEMU) |
| All 16 combinations of accelerometer and gyroscope range | Pass (QEMU) |
| Every 16-bit input in every range is at most half an output unit off | Pass (QEMU) |
| Each axis converted separately; an unknown range is rejected and leaves the output unchanged | Pass (QEMU) |
| `mpu6500_convert()`: uses the ranges of the instance; NULL, missing init and an invalid stored range are rejected | Pass (QEMU) |
| Calibration: average per axis and rounding, 70 000 samples at the range ends, restart, no samples | Pass (QEMU) |
| Calibration limits: conversion to counts; at and just above each limit, every axis, both signs; a rejected result keeps the old offset | Pass (QEMU) |
| Offset subtraction per axis and at the largest possible difference (±65 535 counts) | Pass (QEMU) |
| `mpu6500_calibrate_gyro()`: NULL, missing init, 0 samples and limits out of range are rejected (the sampling loop is tested in `test/mpu6500_driver_qemu/`, the repetition in `main.c` on the board only); `mpu6500_init()` clears an old offset | Pass (QEMU) |

Result 2026-12-13: `22 Tests 0 Failures 0 Ignored`. Errors were built in on purpose to check the tests, and each made at
least one test fail: wrong rounding of negative values, exchanged ranges, no spread check, no absolute value in the offset
check, offset added instead of subtracted, exchanged limits, old offset kept by `mpu6500_init()`. Not run in CI; coverage not measured.

## Measurements

Release build, ESP-IDF v6.1.1, `idf.py size` (identical locally and in CI):

| Version | Flash code | Flash data | DRAM used | Image |
|---|---|---|---|---|
| Step 3 (`4fa4edb`) | 72 092 B | 33 524 B | 49 983 B of 321 296 B | 151 283 B |
| Step 4 (I²C scan, local build) | 85 758 B | 37 812 B | 51 755 B of 321 296 B (16.11 %) | not recorded |
| Step 5 task 1 (BMP280 chip ID, local build) | 89 196 B | 39 020 B | 51 763 B of 321 296 B (16.11 %) | not recorded |
| Step 5 task 2 (BMP280 calibration, local build) | 89 716 B | 39 220 B | 51 787 B of 321 296 B (16.12 %) | 176 303 B |
| Step 5 task 3a (BMP280 settings, local build) | 90 508 B | 39 412 B | 51 787 B of 321 296 B (16.12 %) | 177 287 B |
| Step 5 task 3b (BMP280 raw readout incl. review fixes, local build) | 91 184 B | 39 700 B | 51 811 B of 321 296 B (16.13 %) | 178 251 B |
| Step 5 task 3c (BMP280 compensation, local build) | 92 358 B | 39 812 B | 51 811 B of 321 296 B (16.13 %) | 179 537 B |
| v0.4.0 (Step 5 complete incl. pressure overflow guards, local build) | 92 698 B | 39 812 B | 51 811 B of 321 296 B (16.13 %) | 179 877 B |
| Step 6 task 1 (MPU-6500 identity check, local build) | 93 310 B | 40 028 B | 51 819 B of 321 296 B (16.13 %) | 180 705 B |
| Step 6 task 2 (MPU-6500 settings, local build) | 93 928 B | 40 196 B | 51 827 B of 321 296 B (16.13 %) | 181 491 B |
| Step 6 register clearing (ADR-021, local build) | 94 438 B | 40 396 B | 51 827 B of 321 296 B (16.13 %) | 182 201 B |
| Step 6 raw readout (local build) | 94 894 B | 40 644 B | 51 827 B of 321 296 B (16.13 %) | 182 905 B |
| Step 6 task 3b (MPU-6500 unit conversion, local build) | 95 398 B | 40 796 B | 51 835 B of 321 296 B (16.13 %) | 183 561 B |
| Step 6 task 4 (MPU-6500 gyroscope calibration, local build) | 96 690 B | 41 164 B | 51 843 B of 321 296 B (16.14 %) | 185 221 B |
| Step 6 task 5 (MPU-6500 detection of lost settings, local build) | 96 882 B | 41 308 B | 51 843 B of 321 296 B (16.14 %) | 185 557 B |
| v0.5.0 (Step 6 complete, version change only, local build) | 96 882 B | 41 308 B | 51 843 B of 321 296 B (16.14 %) | 185 557 B |

- Main loop period: 10 ms (design value, one FreeRTOS tick). Heartbeat interval: 1000 ms, read from
  log timestamps. **Loop jitter and CPU load have not been measured yet.**
- Button contact bounce time: not measured (no logic analyser yet).
- Main task stack (4096 B): minimum free 3344 B (high-water mark, so at most 752 B used) during boot, button
  events and 9 s of heartbeat, on board. Leaves a large margin; the stack size is kept at the IDF default.
  With the I²C scan: 3344 B on the normal path, 3296 B when the scan fails with a timeout.
  With BMP280 init (task 3a, normal path): 3228 B. With a forced measurement every second (task 3b): 3212 B. With compensation (task 3c): 3212 B. With MPU-6500 init (Step 6 tasks 1 and 2): 3196 B. With the MPU-6500 raw readout: 3148 B. With unit conversion: 3148 B. With gyroscope calibration: 3116 B. With the settings check (normal path and lost settings): 3148 B.
- Boot time: the gyroscope calibration adds 1.05 s per attempt (log timestamps), at most about 5.3 s for 5 attempts. The
  button is not sampled during this time.
- BMP280 forced measurement: start-to-result time 11.03–11.07 ms (`wait_us`, `esp_timer`, 10 samples on board) =
  one 10 ms loop period plus the status and data reads; the conversion itself (max. 6.4 ms, datasheet table 13)
  is not measured separately. Task 3c: 11.12–11.14 ms (18 samples).
- BMP280 noise at x1/x1, filter off, sensor at rest on the desk (18 samples, task 3c): temperature 23.92–23.94 °C,
  pressure 89 296–89 310 Pa (14 Pa peak-to-peak).
- I²C scan duration: the `init` and `done` log lines were about 10 ms apart in Step 4 (since Step 6 the 100 ms
  sensor power-up wait lies between them); the stuck-bus case takes one 50 ms
  probe timeout (log timestamps, not a dedicated measurement). The size increase over Step 3 comes mainly from the
  ESP-IDF I²C master driver (not broken down with a map file).

## Code quality

- Compiler: ESP-IDF `-Wall` plus `-Wextra -Wshadow -Wdouble-promotion`; any warning in project code
  fails CI.
- Cppcheck on project sources, plus a subset of MISRA C:2012 checked with the Cppcheck addon.
  This is not a MISRA compliance claim; deviations are listed in [docs/deviations.md](docs/deviations.md).
- Requirements, verification method and status per requirement: [docs/SRS.md](docs/SRS.md) (Steps 5 to 7).
- Coding rules: [docs/coding-standard.md](docs/coding-standard.md). Contribution and commit rules:
  [CONTRIBUTING.md](CONTRIBUTING.md).

## Known issues and limitations

- The boot banner's build date (`built=`) is not updated on incremental builds. Root cause not
  confirmed yet.
- An overrun of the 10 ms loop period is not detected (the return value of `vTaskDelayUntil` is
  ignored). Deadline-miss counting is planned for Level 2.
- A BMP280 read error drops the measurement and the next heartbeat starts a new one; there is no re-init or
  DEGRADED mode yet (Step 8, deviation DEV-004). Not tested on board: the read-timeout path (`ESP_ERR_NOT_FINISHED`
  for 30 ms) and a disconnect between start and read.
- A failed MPU-6500 read is dropped in the same way and repeated with the next heartbeat (DEV-004).
- If only the MPU-6500 loses power and comes back, it has lost its settings. Every read is then rejected
  (`read: settings lost`, SRS-MPU-011) until the ESP32 is reset; automatic re-init follows in Step 8 (DEV-004).

- The gyroscope offset is measured only at boot. It changes with temperature (0.24 °/s per °C according to the datasheet),
  which is not corrected. A slow constant rotation during the calibration is taken for an offset.

- The LCD cannot answer (RW at GND), so a missing or wrongly wired display is not detected. After an
  LCD error the display is not used again until the ESP32 is reset, and it can keep showing old text. The width of the E pulse has not been measured.

## Future work

Steps 7–10 above. Next: page 2 of the LCD and page change with the BOOT button (Step 7). Running the QEMU unit tests in CI is postponed.

## License

[MIT](LICENSE)
