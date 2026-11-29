# Changelog

All notable changes to this project are documented in this file.

The format is based on [Keep a Changelog](https://keepachangelog.com/en/1.1.0/),
and this project adheres to [Semantic Versioning](https://semver.org/spec/v2.0.0.html).

## [Unreleased]

### Changed
- Coding standard adopts a Barr-C:2018 subset: operator-precedence rule C10, `g_` prefix for globals,
  module-name prefix for public functions; departures (120-column limit, no `p_`/`b_` prefixes) documented
  in `docs/coding-standard.md` §9.
- `TAG` in `main.c` is now `const char *const`, as required by the naming rules (§9).

## [0.2.0] - 2026-11-28

### Added
- On-board blue LED (GPIO8, active LOW) blinking with the 1 s heartbeat (#18).
- BOOT button (GPIO9, active LOW) sampled every 10 ms with a 30 ms counter-based debounce;
  logs press count and hold time (#18).
- Log format standard `TAG: event: detail key=value (err=NAME/0xHEX)`, see `docs/logging.md` (#19).
- Hardware notes and pin table (`docs/hardware.md`).
- CI: clang-format 18.1.8 check and Cppcheck MISRA C:2012 addon check, both required on `main`
  (#16, #17). Deviations recorded in `docs/deviations.md`.
- README, CHANGELOG and MIT license.

### Changed
- Main loop period 1 s → 10 ms; heartbeat kept at 1000 ms (#18).
- Extra compiler warnings for project code: `-Wextra -Wshadow -Wdouble-promotion` (#16).

## [0.1.0] - 2026-11-25

### Added
- Boot banner: firmware version, IDF version, chip model/revision, flash size, reset reason (#13).
- 1 s heartbeat log with uptime (#13).
- Console on the internal USB-Serial/JTAG; 4 MB flash configuration (#13).
- CI: ESP-IDF v6.1.1 build (warnings in project code fail the build) and Cppcheck (#14, #15).

[Unreleased]: https://github.com/yusufsmnc/01-esp32c3-multisensor-monitor/compare/v0.2.0...HEAD
[0.2.0]: https://github.com/yusufsmnc/01-esp32c3-multisensor-monitor/compare/v0.1.0...v0.2.0
[0.1.0]: https://github.com/yusufsmnc/01-esp32c3-multisensor-monitor/releases/tag/v0.1.0
