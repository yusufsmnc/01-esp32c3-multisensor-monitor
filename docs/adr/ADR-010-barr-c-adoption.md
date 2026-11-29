# ADR-010: Adopt a Barr-C:2018 subset

- **Status:** accepted
- **Date:** 2026-11-29
- **Implemented in:** #22 (standard), review follow-up in `docs/reviews/2026-11-29-barr-c-subset.md`

## Context

The project coding standard (`docs/coding-standard.md`) was based on MISRA C, CERT C and NASA/JPL
"Power of 10". The Barr Group Embedded C Coding Standard (Barr-C:2018) covers readability and naming,
which MISRA largely leaves open. The code in `main/` and `.clang-format` were compared with Barr-C.

Already met: braces on every `if`/`else`/loop body (rule C4, clang-format `InsertBraces`), 4-space
indentation without tabs, one header per module with include guards, module prefixes on public functions,
`_t` types, `UPPER_SNAKE_CASE` macros, `static inline` instead of function-like macros, no `goto`,
no `#if 0`.

In conflict:

1. **Line length:** Barr-C allows at most 80 characters; the project uses `ColumnLimit: 120`. At the time,
   48 lines were longer than 80, mostly `ESP_LOGx` calls with several `key=value` fields and their
   MISRA deviation comments.
2. **Variable prefixes:** Barr-C asks for `g_` (global), `p_`/`pp_` (pointer), `b_` (bool) and `h_`
   (handle). The project follows the ESP-IDF convention: `s_` for file-local variables, no type prefixes.

Missing: **operator precedence.** Barr-C (and MISRA Rule 12.1, advisory) asks for parentheses instead of
relying on precedence in mixed expressions. The standard had no such rule; the code already mostly
complied.

## Options

- Line length: keep 120 as a documented departure / reduce to 80 (clang-format re-wraps 48 lines) / 100.
- Prefixes: all Barr-C prefixes / only `g_` / none.
- Precedence: add rule C10 / do not add.

## Decision

- Keep **120 columns** as a documented departure. Wrapping log calls at 80 splits one log event over
  several lines without making it clearer, and 120 is already enforced by the clang-format CI check.
- Adopt **only the `g_` prefix**, for globals with external linkage: they are the riskiest shared state,
  and the prefix makes every use visible in review. `p_`/`b_`/`h_` repeat the type in the name (the editor
  already shows it) and would mix styles with ESP-IDF APIs. `s_` stays.
- Add rule **C10** (parenthesize mixed operators, advisory, MISRA Rule 12.1 + Barr-C).
- Fix `TAG` in `main.c` to `static const char *const`, as in the other modules.

## Consequences

- `docs/coding-standard.md` lists Barr-C:2018 as a source, contains C10 and the naming rules, and lists the
  Barr-C rules not adopted with reasons (§9). Only the Barr-C rules written there apply.
- The independent review of #22 found that the scope of the subset and some naming exceptions were not
  stated; they were added afterwards (see the review record).
- To be re-evaluated for the STM32 levels (3+), where the ESP-IDF naming convention no longer applies.
