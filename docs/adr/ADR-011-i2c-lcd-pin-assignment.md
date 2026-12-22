# ADR-011: I²C and LCD pin assignment, sensor power and addresses

- **Status:** accepted (pin plan approved 2026-11-29; wired and verified on the board: I²C 2026-11-29, LCD 2026-12-22)
- **Date:** 2026-11-29
- **Implemented in:** `docs/hardware.md` (this change); `main/app_config.h` follows in Step 4 (I²C) and Step 7 (LCD)

## Context

Step 4 (I²C bus scan) needs two pins for the I²C bus, and Step 7 needs six pins for the 16x2 HD44780 LCD in
4-bit parallel mode (RS, E, D4–D7; RW tied to GND, see ADR-005 in the project notes). Both sets are chosen
together so that later steps do not have to move wires.

Constraints on the ESP32-C3 SuperMini:

- Pins on the headers: GPIO0–GPIO10, GPIO20, GPIO21, plus 5V, 3V3 and GND (seller pinout image).
- GPIO8 (LED) and GPIO9 (BOOT button) are taken (ADR-008). The pinout image labels them SDA/SCL
  (Arduino default), which does not apply to this firmware.
- GPIO2, GPIO8 and GPIO9 are strapping pins. An external load on GPIO2 could change the boot mode at reset.
- GPIO18/19 are USB D-/D+ (console, ADR-003) and are not on the headers.
- GPIO20/21 are UART0 RX/TX. The console uses USB-Serial/JTAG (`CONFIG_ESP_CONSOLE_USB_SERIAL_JTAG=y`),
  but the ROM bootloader may still print to UART0 TX at reset (not observed on this board).
- GPIO0/1 are the 32 kHz crystal pins; the RTC clock source is the internal RC (`CONFIG_RTC_CLK_SRC_INT_RC=y`),
  so they are free.
- GPIO4–7 are the pad JTAG pins; debugging uses the built-in USB-JTAG, so they are free.
- ESP32-C3 GPIOs are not 5 V tolerant.

## Options

1. **GPIO6/7 for I²C, GPIO10/5/4/3/1/0 for the LCD, GPIO20/21/2 spare** (chosen).
2. I²C on GPIO20/21 (UART0): frees an ADC1-capable pin, but any ROM output on GPIO21 at reset would
   appear on the I²C bus or the LCD.
3. Use GPIO2 for an LCD data line: one more free pin, but adds a load on a strapping pin.

## Decision

| Function | GPIO | Header side |
|---|---|---|
| I²C SDA | GPIO6 | right |
| I²C SCL | GPIO7 | right |
| LCD RS | GPIO10 | right |
| LCD E | GPIO5 | right |
| LCD D4 | GPIO4 | left |
| LCD D5 | GPIO3 | left |
| LCD D6 | GPIO1 | left |
| LCD D7 | GPIO0 | left |
| Spare | GPIO20, GPIO21, GPIO2 | — |

- SDA/SCL are on neighbouring header pins, so the bus can be wired as one cable.
- Both sensor modules are powered from **3V3**, even if a module has its own regulator. Each module's
  pull-up resistors then pull SDA/SCL to at most 3.3 V, which is safe for the ESP32-C3.
- Address straps:
  - BMP280: CSB → 3V3 (selects I²C mode at power-up), SDO → GND → address **0x76**.
  - MPU-6050: AD0 → GND → address **0x68**.
- Expected bus scan result: **0x68 and 0x76**, nothing else.
- The LCD is assumed to be a 5 V module (1602A). RW is tied to GND, so the LCD never drives its data lines and
  never puts 5 V on an ESP32-C3 pin. With a 5 V supply, the HD44780 input HIGH threshold is about 2.2 V, so
  3.3 V outputs are expected to work.

## Consequences

- Spare pins left for later steps: GPIO20, GPIO21 (avoid outputs that matter during reset) and GPIO2
  (strapping: only a load that keeps it at its default level during reset).
- No free ADC1 pin remains (GPIO0–4 are used). Level 1 does not need an analog input; reconsider if one is
  needed later.
- Not verified yet (checked when wiring, or by the Step 4 scan):
  - BMP280 module: pin labels (VCC/GND/SCL/SDA/CSB/SDO) and whether it has a regulator.
  - MPU-6050 (GY-521) module: pin labels (VCC/GND/SCL/SDA/XDA/XCL/AD0/INT); behaviour with 3.3 V on VCC
    if the module has an on-board regulator (dropout).
  - Values of the on-module pull-up resistors (both modules' pull-ups end up in parallel on the bus).
  - LCD supply voltage: the module works from 5 V (2026-12-22; voltage not measured, see `docs/hardware.md`).
  - The addresses 0x68 and 0x76 themselves (checked by the Step 4 scan).
- Revisit if the scan shows a different address, a module does not run at 3.3 V, or the LCD turns out to be a
  3.3 V module.
