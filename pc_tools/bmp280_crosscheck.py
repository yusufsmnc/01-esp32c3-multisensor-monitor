#!/usr/bin/env python3
"""Cross-check the firmware's BMP280 integer compensation against the datasheet's double formula.

Reads an `idf.py monitor` log (file argument or stdin), takes the calibration values from the
`bmp280: init: calib ...` lines and every `bmp280: sample ...` line, and recomputes temperature and pressure
from the same raw values with the floating-point formula of Bosch BMP280 datasheet BST-BMP280-DS001
rev. 1.26, appendix 8.1. That formula is a different method from the firmware's fixed-point code (3.11.3),
so agreement checks the firmware implementation rather than repeating it.

Usage:
    python pc_tools/bmp280_crosscheck.py monitor.log
    python pc_tools/bmp280_crosscheck.py < monitor.log

Exit code 0 if every sample agrees within the tolerances below, 1 otherwise, 2 if the log has no data.
"""

import re
import sys

# Project choice, not a datasheet value: the firmware prints 0.01 degC and whole Pa (Q24.8 truncated),
# so one output step plus one step of rounding difference between the two formulas is accepted.
TEMP_TOL_C = 0.02
PRESS_TOL_PA = 2.0

CALIB_T_RE = re.compile(r"bmp280: init: calib t1=(\d+) t2=(-?\d+) t3=(-?\d+)")
CALIB_P_RE = re.compile(
    r"bmp280: init: calib p1=(\d+) p2=(-?\d+) p3=(-?\d+) p4=(-?\d+) p5=(-?\d+) "
    r"p6=(-?\d+) p7=(-?\d+) p8=(-?\d+) p9=(-?\d+)"
)
SAMPLE_RE = re.compile(r"bmp280: sample temp_centi_c=(-?\d+) press_pa=(\d+) adc_t=(\d+) adc_p=(\d+)")


def compensate_double(cal, adc_t, adc_p):
    """Datasheet appendix 8.1, bmp280_compensate_T_double / _P_double. Returns (degC, Pa)."""
    t1, t2, t3 = cal["t"]
    p1, p2, p3, p4, p5, p6, p7, p8, p9 = cal["p"]

    var1 = (adc_t / 16384.0 - t1 / 1024.0) * t2
    var2 = ((adc_t / 131072.0 - t1 / 8192.0) * (adc_t / 131072.0 - t1 / 8192.0)) * t3
    t_fine = int(var1 + var2)  # C cast (BMP280_S32_t) truncates toward zero, like int()
    temp_c = (var1 + var2) / 5120.0

    var1 = t_fine / 2.0 - 64000.0
    var2 = var1 * var1 * p6 / 32768.0
    var2 = var2 + var1 * p5 * 2.0
    var2 = (var2 / 4.0) + (p4 * 65536.0)
    var1 = (p3 * var1 * var1 / 524288.0 + p2 * var1) / 524288.0
    var1 = (1.0 + var1 / 32768.0) * p1
    if var1 == 0.0:
        return temp_c, 0.0
    p = 1048576.0 - adc_p
    p = (p - (var2 / 4096.0)) * 6250.0 / var1
    var1 = p9 * p * p / 2147483648.0
    var2 = p * p8 / 32768.0
    p = p + (var1 + var2 + p7) / 16.0
    return temp_c, p


def main():
    text = open(sys.argv[1], encoding="utf-8", errors="replace").read() if len(sys.argv) > 1 else sys.stdin.read()

    cal = {}
    m = None
    for m in CALIB_T_RE.finditer(text):
        pass  # last init in the log wins (the sensor may have been re-initialised by a reset)
    if m:
        cal["t"] = [int(g) for g in m.groups()]
    m = None
    for m in CALIB_P_RE.finditer(text):
        pass
    if m:
        cal["p"] = [int(g) for g in m.groups()]
    samples = [[int(g) for g in s.groups()] for s in SAMPLE_RE.finditer(text)]

    if ("t" not in cal) or ("p" not in cal) or not samples:
        print("no calib lines or no sample lines found (log must include the boot)", file=sys.stderr)
        return 2

    worst_t = 0.0
    worst_p = 0.0
    failed = 0
    print(f"{'adc_t':>7} {'adc_p':>7} | {'fw_C':>7} {'ref_C':>9} {'dT':>6} | {'fw_Pa':>7} {'ref_Pa':>10} {'dP':>6}")
    for temp_centi, press_pa, adc_t, adc_p in samples:
        ref_t, ref_p = compensate_double(cal, adc_t, adc_p)
        fw_t = temp_centi / 100.0
        d_t = fw_t - ref_t
        d_p = press_pa - ref_p
        worst_t = max(worst_t, abs(d_t))
        worst_p = max(worst_p, abs(d_p))
        bad = (abs(d_t) > TEMP_TOL_C) or (abs(d_p) > PRESS_TOL_PA)
        failed += int(bad)
        print(
            f"{adc_t:7d} {adc_p:7d} | {fw_t:7.2f} {ref_t:9.4f} {d_t:+6.3f} | "
            f"{press_pa:7d} {ref_p:10.2f} {d_p:+6.2f}{'  <-- FAIL' if bad else ''}"
        )

    print(f"samples={len(samples)} max_dT_C={worst_t:.4f} max_dP_Pa={worst_p:.2f} "
          f"tol_C={TEMP_TOL_C} tol_Pa={PRESS_TOL_PA} failed={failed}")
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
