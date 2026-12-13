#!/usr/bin/env python3
"""Cross-check the firmware's MPU-6500 unit conversion against exact fractions.

Reads an `idf.py monitor` log (file argument or stdin) and recomputes every `mpu6500: sample ...` line from the
`mpu6500: raw ...` line that follows it. The calculation uses the sensitivities of PS-MPU-6500A rev. 1.1
(3.1, 3.2) as exact fractions, rounded to nearest with ties away from zero, so the result must match exactly.

The raw counts are logged without offset correction. For samples marked `calibrated=1` the offset of the last
`mpu6500: calib: done ...` line is subtracted first. An offset is valid only until the next boot (`app: boot:` line);
calibrated samples without a known offset are skipped and counted.

With --table it prints the reference values for the two range ends that are used in test/mpu6500_convert_qemu/.

Usage:
    python pc_tools/mpu6500_crosscheck.py monitor.log [--accel-g 8] [--gyro-dps 1000]
    python pc_tools/mpu6500_crosscheck.py --table

The ranges must be the ones the firmware was built with (main/app_config.h); the defaults are the project's.
Exit code 0 if every value matches, 1 otherwise, 2 if the log has no sample that can be checked.
"""

import argparse
import re
import sys
from fractions import Fraction

ACCEL_LSB_PER_G = {2: Fraction(16384), 4: Fraction(8192), 8: Fraction(4096), 16: Fraction(2048)}
GYRO_LSB_PER_DPS = {250: Fraction(131), 500: Fraction("65.5"), 1000: Fraction("32.8"), 2000: Fraction("16.4")}

AXES = ("accel_x", "accel_y", "accel_z", "gyro_x", "gyro_y", "gyro_z")
LINE_RE = re.compile(
    r"mpu6500: (?:"
    r"sample accel_x_mg=(-?\d+) accel_y_mg=(-?\d+) accel_z_mg=(-?\d+) "
    r"gyro_x_centi_dps=(-?\d+) gyro_y_centi_dps=(-?\d+) gyro_z_centi_dps=(-?\d+)(?: calibrated=([01]))?"
    r"|raw accel_x=(-?\d+) accel_y=(-?\d+) accel_z=(-?\d+) gyro_x=(-?\d+) gyro_y=(-?\d+) gyro_z=(-?\d+)"
    r"|calib: done offset_x=(-?\d+) offset_y=(-?\d+) offset_z=(-?\d+))"
    r"|app: (boot): "
)


def round_half_away(value):
    """Nearest integer; a tie rounds away from zero."""
    magnitude = int(abs(value) + Fraction(1, 2))  # int() truncates, the argument is not negative
    return magnitude if value >= 0 else -magnitude


def accel_mg(counts, range_g):
    return round_half_away(counts * 1000 / ACCEL_LSB_PER_G[range_g])


def gyro_centi_dps(counts, range_dps):
    return round_half_away(counts * 100 / GYRO_LSB_PER_DPS[range_dps])


def print_table():
    for range_g in ACCEL_LSB_PER_G:
        print(f"accel {range_g:5d} g    min={accel_mg(-32768, range_g)} max={accel_mg(32767, range_g)} mg")
    for range_dps in GYRO_LSB_PER_DPS:
        print(f"gyro  {range_dps:5d} dps  min={gyro_centi_dps(-32768, range_dps)} "
              f"max={gyro_centi_dps(32767, range_dps)} centi_dps")


def read_pairs(text):
    """(converted, raw, offset) for every sample line directly followed by its raw line; a cut-off log loses only that
    pair. offset is None if the sample is marked as calibrated but no calibration line was seen since the last boot."""
    pairs = []
    sample = None
    calibrated = False
    offset = None
    for match in LINE_RE.finditer(text):
        groups = match.groups()
        if groups[0] is not None:
            sample = [int(g) for g in groups[:6]]
            calibrated = groups[6] == "1"
        elif groups[7] is not None:
            if sample is not None:
                pairs.append((sample, [int(g) for g in groups[7:13]], offset if calibrated else [0, 0, 0]))
            sample = None
        elif groups[13] is not None:
            offset = [int(g) for g in groups[13:16]]
        else:
            sample = None
            offset = None
    return pairs


def main():
    parser = argparse.ArgumentParser(description="Cross-check the MPU-6500 unit conversion in a monitor log.")
    parser.add_argument("log", nargs="?", help="monitor log; stdin if omitted")
    parser.add_argument("--accel-g", type=int, choices=sorted(ACCEL_LSB_PER_G), default=8)
    parser.add_argument("--gyro-dps", type=int, choices=sorted(GYRO_LSB_PER_DPS), default=1000)
    parser.add_argument("--table", action="store_true", help="print the reference values for the range ends")
    args = parser.parse_args()

    if args.table:
        print_table()
        return 0

    if args.log:
        with open(args.log, encoding="utf-8", errors="replace") as log:
            text = log.read()
    else:
        text = sys.stdin.read()

    pairs = read_pairs(text)
    if not pairs:
        print("no 'mpu6500: sample' line followed by a 'mpu6500: raw' line found", file=sys.stderr)
        return 2
    total = len(pairs)
    pairs = [pair for pair in pairs if pair[2] is not None]
    if not pairs:
        print("only calibrated samples without a 'mpu6500: calib: done' line before them (log must include the boot)",
              file=sys.stderr)
        return 2

    failed = 0
    for number, (sample, raw, offset) in enumerate(pairs, start=1):
        expected = [accel_mg(c, args.accel_g) for c in raw[:3]]
        expected += [gyro_centi_dps(c - o, args.gyro_dps) for c, o in zip(raw[3:], offset)]
        for axis, counts, got, want in zip(AXES, raw, sample, expected):
            if got != want:
                failed += 1
                print(f"sample {number}: {axis} raw={counts} firmware={got} expected={want}  <-- FAIL")

    print(f"samples={len(pairs)} values={len(pairs) * len(AXES)} failed={failed} skipped={total - len(pairs)} "
          f"accel_g={args.accel_g} gyro_dps={args.gyro_dps}")
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
