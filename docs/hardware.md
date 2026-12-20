# Hardware

## Board

| Item | Value | Verified |
|---|---|---|
| Board | ESP32-C3 SuperMini (clone design, ESP32-C3FN4) | Boot log, 2026-11-20 |
| Chip revision | v0.4 | Boot log |
| Flash | 4 MB, DIO, 80 MHz | Boot log |
| USB / console | Internal USB-Serial/JTAG (no external USB-UART chip) | Device manager |

Pin data below comes from the seller's schematic. SuperMini revisions differ, so each pin is marked
with how it was confirmed on the actual board.

## Pin assignment

| Function | GPIO | Circuit (schematic) | Active level | Verified on board |
|---|---|---|---|---|
| Status LED (blue, on-board) | GPIO8 | 3.3 V → 5.1 kΩ → LED → GPIO8 (pin sinks current); 10 kΩ pull-up | LOW = on | Yes: LED on when log says `led=on` |
| Button (BOOT, on-board) | GPIO9 | 10 kΩ pull-up to 3.3 V, button to GND; internal pull-up also enabled | LOW = pressed | Yes: 10 presses → 10 events |
| Power LED (red) | — | VSYS → resistor → LED → GND | always on | Yes |
| I²C SDA | GPIO6 | Module pull-ups to 3.3 V (values not verified) | — | Yes: bus scan finds both sensors |
| I²C SCL | GPIO7 | Module pull-ups to 3.3 V (values not verified) | — | Yes: bus scan finds both sensors |
| LCD RS / E | GPIO10 / GPIO5 | Direct, LCD RW tied to GND | — | No: wired in Step 7 |
| LCD D4 / D5 / D6 / D7 | GPIO4 / GPIO3 / GPIO1 / GPIO0 | Direct | — | No: wired in Step 7 |
| Spare | GPIO20, GPIO21, GPIO2 | GPIO21 = UART0 TX, GPIO2 = strapping pin | — | — |

Configuration constants: [`main/app_config.h`](../main/app_config.h). The reasons for this pin choice are in
[ADR-011](adr/ADR-011-i2c-lcd-pin-assignment.md).

## I²C wiring (Step 4)

Both sensor modules are powered from 3V3, so their pull-up resistors cannot pull SDA/SCL above 3.3 V
(ESP32-C3 pins are not 5 V tolerant).

| Board pin | BMP280 module | GY-521 module (labelled MPU-6050, chip: MPU-6500) |
|---|---|---|
| 3V3 | VCC | VCC |
| GND | GND | GND |
| GPIO6 (SDA) | SDA | SDA |
| GPIO7 (SCL) | SCL | SCL |
| 3V3 | CSB (I²C mode) | — |
| GND | SDO (address 0x76) | AD0 (address 0x68) |
| — | — | XDA, XCL, INT: not connected |

Expected I²C addresses: **0x76** (BMP280) and **0x68** (MPU-6500).

| Item | Status |
|---|---|
| BMP280 module pin labels (VCC/GND/SCL/SDA/CSB/SDO) | Not verified: check on the module before wiring |
| BMP280 module regulator | Not verified: purple 6-pin modules are usually 3.3 V only |
| GY-521 module pin labels (VCC/GND/SCL/SDA/XDA/XCL/AD0/INT) | Not verified: check on the module before wiring |
| Chip on the GY-521 module | MPU-6500, read on board 2026-12-12: WHO_AM_I = 0x70, `PWR_MGMT_1` = 0x01 after a device reset (ADR-019). The chip marking was not read |
| Pull-up resistor values on the modules | Not verified |
| Addresses 0x76 and 0x68 | Verified on board 2026-11-29: boot scan finds exactly 0x68 and 0x76 |

## LCD wiring (Step 7, planned)

16x2 1602A (HD44780), 4-bit parallel, RW → GND, contrast through a 10 kΩ potentiometer. The supply is assumed to
be 5 V (**not verified**, checked in Step 7). Because RW is tied to GND, the LCD only receives data and never drives
its data lines. Its internal pull-ups on RS and D4–D7 remain, so a 10 kΩ pull-down on each of these lines is planned, and one
on E to keep it low during boot (calculated from the HD44780U datasheet, not measured).

## Why strapping pins GPIO8/GPIO9 are used

GPIO2, GPIO8 and GPIO9 are ESP32-C3 strapping pins; GPIO18/19 are USB D-/D+. GPIO8/9 are used
anyway because the board's only user LED and button are hard-wired to them:

- The board's 10 kΩ pull-ups hold GPIO8 and GPIO9 HIGH during reset, which selects normal SPI boot.
- Both pins are configured only after boot. The LED driver latches the "off" level before enabling
  the output, so the active-low LED does not flash at start-up.
- Side effect (expected): holding BOOT while pressing RESET enters download mode.
- The pinout image labels GPIO8/9 as SDA/SCL (Arduino default). They are taken by the LED and button
  on this board, so I²C uses GPIO6/7 instead (ADR-011).

## Button sampling and debounce

The button is sampled every 10 ms in the main loop (`APP_LOOP_PERIOD_MS`, one FreeRTOS tick) instead
of using a GPIO interrupt. A bouncing contact fires many interrupts per press, and debounce needs a
time base anyway; periodic sampling keeps CPU cost bounded and all logic in one task (no ISR, no
shared state).

A new state is accepted after 3 consecutive samples (`APP_BUTTON_DEBOUNCE_SAMPLES`) that differ from
the current debounced state, i.e. 30 ms; any sample back at the old level restarts the count. A press
is therefore reported 30–40 ms after it starts, and the hold time has 10 ms resolution. The contact
bounce time of this board's button has not been measured (no oscilloscope or logic analyser yet).

## References

- ESP32-C3 SuperMini seller manual with schematic and pinout (third-party):
  <https://fabacademy.org/2026/labs/bottrop/students/nico-freiherr/files/week06/ESP32_C3_super_mini.pdf>
- ESP32-C3 datasheet, section "Strapping Pins" (Espressif).
