# Logging standard

All firmware logs go to the USB-Serial/JTAG console (COM6, see [hardware](hardware.md)).
The goal: anyone reading a captured log can tell **which module**, **what happened** and **why it
failed** without a debugger, and the log can be filtered with `grep`.

## Line format

```
I (1234) led: init: gpio=8 active_level=0
│  │     │    │     └─ detail: key=value pairs, space separated
│  │     │    └─ event: short lowercase name, followed by ':'
│  │     └─ module = ESP-IDF TAG (one per source module)
│  │
│  └─ milliseconds since boot (FreeRTOS tick, CONFIG_LOG_TIMESTAMP_SOURCE_RTOS)
└─ level: E / W / I / D / V
```

Error lines append the error code in parentheses:

```
E (1234) button: init: gpio config failed (err=ESP_ERR_INVALID_ARG/0x102)
```

### Rules

| # | Rule | Why |
|---|---|---|
| L1 | Each source module defines exactly one `static const char *const TAG = "<module>";` (block scope if only one function logs — MISRA Rule 8.9). The module name is **not** repeated in the message. | ESP-IDF already prints the TAG; repeating it (`led: [led] init`) only adds noise. |
| L2 | Message = `event: detail`. The event is a short lowercase word or phrase (`init`, `boot`, `alive`, `button`). | One `grep "led: init"` finds every LED init line. |
| L3 | Details are `key=value` pairs; units go into the key suffix (`held_ms=140`, `size_bytes=4194304`). Free words are allowed only for the state right after the event (`button: pressed presses=3`). | Machine-parsable; units are never ambiguous. |
| L4 | Failures end with `(err=%s/0x%x)` using `esp_err_to_name(err)` and the raw value cast to `unsigned`. | The name is readable; the hex value stays valid even if the name table is disabled (`UNKNOWN ERROR`). |
| L5 | Every `ESP_LOGx` call carries the DEV-002 suppression comment on the line above ([deviations](deviations.md)). | ESP-IDF log macros trigger MISRA Rules 10.1/10.4 in their expansion. |
| L6 | No logging from ISRs (coding standard I1). | `ESP_LOGx` may block on the console. |
| L7 | No project log wrapper macro. | The MISRA suppression is needed where the macro expands, so a wrapper would not remove it — it would only add a layer. |

## Levels

| Level | Use for | Example |
|---|---|---|
| `E` | A function is lost: init failed, peripheral unusable. | `led: init: gpio config failed (err=...)` |
| `W` | Recoverable error or degraded operation; the system keeps running. | `app: led: set failed (err=...)` |
| `I` | State changes and discrete events: boot info, init results, button events, mode changes; plus the 1 Hz heartbeat. | `app: alive: count=12 uptime_ms=12010 led=on` |
| `D` | Detailed data more often than once per second (e.g. every loop). | — (none yet) |
| `V` | Bus-level tracing during bring-up only. | — |

Build configuration (`sdkconfig.defaults`): default **and** maximum level are INFO, so `D`/`V` calls
are compiled out of the binary — they cost no flash or CPU. To debug a module, raise the levels in
`menuconfig` locally; do not commit that change.

## Repeated errors

A failure that persists must not flood the console (and the console must not slow the control loop):

- A condition that repeats every loop is logged **on change** — once when it starts (with `err=`),
  once when it clears — plus a counter if needed. Applies to sensor reads from Step 5 onwards.
- Periodic `I` lines are the heartbeat and one sample line per sensor, each at most 1 Hz. A sensor may add one line with
  the raw counts of the same sample (MPU-6500), so that the conversion can be checked on a PC. A failed sensor read warns at
  the same rate instead of on change (deviation DEV-004, until Step 8). An MPU-6500 that lost its settings gives two
  warnings per second, one from the driver and one from the application, until the ESP32 is reset. The current `led: set failed` warning is
  bounded to the heartbeat rate (1 Hz) because it is only attempted there.

## Current log lines

| Module (TAG) | Level | Message |
|---|---|---|
| `app` | I | `boot: fw=<ver> idf=<ver> built=<date> <time>` |
| `app` | I | `chip: model=<n> rev=v<major>.<minor> cores=<n>` |
| `app` | I / W | `flash: size_bytes=<n>` / `flash: size read failed (err=...)` |
| `app` | I | `reset: reason=<NAME> code=<n>` |
| `app` | I | `button: pressed presses=<n>` / `button: released held_ms=<n>\|unknown` (`unknown`: held since boot, start not seen) |
| `app` | W | `led: set failed (err=...)` |
| `app` | I | `alive: count=<n> uptime_ms=<n> led=on\|off\|n/a stack_free_min_bytes=<n> lcd_us=<n>` (`lcd_us`: duration of the LCD update in this heartbeat, 0 without a working LCD) |
| `led` | I / E | `init: gpio=<n> active_level=<0\|1>` / `init: gpio config failed (err=...)` |
| `button` | I / E | `init: gpio=<n> active_level=<0\|1> debounce_ms=<n> pressed=<0\|1>` / `init: gpio config failed (err=...)` |
| `i2c` | I / E | `init: sda=<n> scl=<n> port=<n>` / `init: bus create failed (err=...)` |
| `i2c` | I / E | `scan: found addr=0x<hh>`, `scan: done found=<n>` / `scan: probe failed addr=0x<hh> (err=...)` |
| `bmp280` | I | `init: chip_id=0x<hh> addr=0x<hh>`, `init: calib t1=<n> … p9=<n>` (2 lines), `init: configured ctrl_meas=0x<hh> config=0x<hh> mode=sleep` |
| `bmp280` | E / W | `init: <what> failed addr=0x<hh> (err=...)`, `init: BME280 found …`, `init: unknown chip_id=0x<hh> …`, `init: read-back mismatch …` / `init: remove device failed (err=...)` |
| `app` | I / W | `bmp280: sample temp_centi_c=<n> press_pa=<n> adc_t=<n> adc_p=<n> tries=<n> wait_us=<n>` / `bmp280: start\|read\|compensate failed … (err=...)` |
| `mpu6500` | I | `init: who_am_i=0x<hh> addr=0x<hh>`, `init: readback pwr_mgmt_1=0x<hh> … accel_config2=0x<hh> match=<0\|1>`, `init: cleared user_ctrl=0x<hh> fifo_en=0x<hh> gyro_offset_x=0x<hhhh> … match=<0\|1>`, `init: accel offset registers x=0x<hhhh> y=0x<hhhh> z=0x<hhhh>` |
| `mpu6500` | E / W | `init: add device\|who_am_i read\|configure\|clear leftovers\|accel offset read failed addr=0x<hh> (err=...)`, `init: unknown who_am_i=0x<hh> expected=0x<hh> addr=0x<hh> (err=...)` / `init: remove device failed (err=...)` |
| `mpu6500` | I / W | `calib: samples=<n> min_x=<n> max_x=<n> … max_z=<n>`, `calib: done offset_x=<n> offset_y=<n> offset_z=<n>` (sensor counts) / `calib: rejected, sensor moved or offset too large (err=...)`, `calib: read failed samples=<n> (err=...)` |
| `mpu6500` | W | `read: settings lost smplrt_div=0x<hh> … accel_config2=0x<hh> (err=...)` (values read from the sensor) |
| `app` | I / W | `mpu6500: sample accel_x_mg=<n> … gyro_z_centi_dps=<n> calibrated=<0\|1>` (0.01 °/s, gyroscope offset subtracted), `mpu6500: raw accel_x=<n> … gyro_z=<n>` (sensor counts, without offset correction) / `mpu6500: read\|convert failed (err=...)`, `mpu6500: not calibrated attempts=<n> (err=...)` |
| `lcd1602` | I / E | `init: sent rs=<n> e=<n> d4=<n> d5=<n> d6=<n> d7=<n>` (GPIO numbers; `sent`: the display cannot answer) / `init: failed (err=...)` |
| `app` | W | `lcd: write failed (err=...)` (once; the LCD is then no longer used) |
