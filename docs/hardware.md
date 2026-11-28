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
| I²C (BMP280, MPU6050) | TBD (Step 4) | — | — | — |
| LCD 4-bit parallel | TBD (Step 7) | — | — | — |

Configuration constants: [`main/app_config.h`](../main/app_config.h).

## Why strapping pins GPIO8/GPIO9 are used

GPIO2, GPIO8 and GPIO9 are ESP32-C3 strapping pins; GPIO18/19 are USB D-/D+. GPIO8/9 are used
anyway because the board's only user LED and button are hard-wired to them:

- The board's 10 kΩ pull-ups hold GPIO8 and GPIO9 HIGH during reset, which selects normal SPI boot.
- Both pins are configured only after boot. The LED driver latches the "off" level before enabling
  the output, so the active-low LED does not flash at start-up.
- Side effect (expected): holding BOOT while pressing RESET enters download mode.
- The pinout image labels GPIO8/9 as SDA/SCL (Arduino default). They are taken by the LED and button
  on this board, so I²C will use other pins.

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
