"""Fit the LTR303 enclosure factor k for ATC+LUXCAL.

Input CSV, one row per light level: ds,ref
  ds  = "ds" value printed by ATC+LUX=? (uncalibrated datasheet lux)
  ref = reference lux meter reading at the sensor window, same moment
Model lux = k * ds (through the origin: dark is 0 lux), least squares.

  python tools/calib/fit_lux.py points.csv
  python tools/calib/fit_lux.py            # self-test
"""
import csv
import sys


def fit_k(pairs):
    sxy = sum(x * y for x, y in pairs)
    sxx = sum(x * x for x, _ in pairs)
    if sxx == 0:
        raise ValueError("all ds values are 0")
    return sxy / sxx


def report(pairs):
    k = fit_k(pairs)
    print(f"k = {k:.4f}  ({len(pairs)} points)")
    print("    ds       ref     k*ds    err%")
    for x, y in pairs:
        e = 100.0 * (k * x - y) / y if y else float("nan")
        print(f"{x:8.1f} {y:8.1f} {k * x:8.1f} {e:7.1f}")
    print(f"\nATC+LUXCAL={k:.4f}\nATC+SAVE")
    return k


def main():
    if len(sys.argv) < 2:
        assert abs(fit_k([(10, 25), (100, 250), (400, 1000)]) - 2.5) < 1e-9
        assert abs(fit_k([(100, 190), (100, 210)]) - 2.0) < 1e-9
        print("fit_lux self-test OK")
        return
    with open(sys.argv[1], newline="") as f:
        pairs = [(float(r[0]), float(r[1])) for r in csv.reader(f)
                 if r and not r[0].strip().startswith(("#", "ds"))]
    if len(pairs) < 3:
        sys.exit("need at least 3 light levels")
    report(pairs)


if __name__ == "__main__":
    main()
