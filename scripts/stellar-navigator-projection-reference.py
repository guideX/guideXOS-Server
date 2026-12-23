"""Validate guest display vectors with CSPICE spkpos in the selected frame."""
import hashlib
import json
from pathlib import Path
import re
import sys

import spiceypy as spice

SPK_SHA = "c1c7feeab882263fc493a9d5a5b2ddd71b54826cdf65d8d17a76126b260a49f2"
N = r"([+-]?\d+\.\d+)"
RECORD = re.compile(r"STELLAR_NAVIGATOR_PROJECTION frame=(equatorial|ecliptic)"
                    r" origin_naif=(\d+) target_naif=(\d+) et_tdb_s=" + N +
                    r" units=km xyz=\(" + ",".join([N] * 3) + r"\)")


def main():
    spk, serial, output = map(Path, sys.argv[1:4])
    if hashlib.sha256(spk.read_bytes()).hexdigest() != SPK_SHA:
        raise SystemExit("Unexpected DE440s SPK")
    text = re.sub(r"\[KERNEL-HEARTBEAT\] ticks=[0-9A-Fa-f]+ source=PIT_IRQ0\r?\n",
                  "", serial.read_text(encoding="utf-8-sig", errors="replace"))
    comparisons, failures = [], []
    spice.furnsh(str(spk))
    try:
        for match in RECORD.finditer(text):
            frame, origin, target, et, *values = match.groups()
            origin, target, et = int(origin), int(target), float(et)
            name = "J2000" if frame == "equatorial" else "ECLIPJ2000"
            expected, _ = spice.spkpos(str(target), et, name, "NONE", str(origin))
            errors = [abs(float(a) - float(b)) for a, b in zip(values, expected)]
            comparisons.append(dict(frame=frame, origin=origin, target=target, et=et,
                                    axis_error_km=errors))
            if max(errors) > 0.0005:
                failures.append(f"{frame} {target}/{origin} at {et}: {errors}")
    finally:
        spice.kclear()
    required = {(f, o, t) for f in ("equatorial", "ecliptic")
                for o, t in ((10, 399), (10, 301), (10, 5), (3, 301))}
    seen = {(c["frame"], c["origin"], c["target"]) for c in comparisons}
    if required - seen:
        failures.append(f"Missing comparisons: {sorted(required - seen)}")
    report = dict(passed=not failures, tolerance_km=0.0005, comparisons=comparisons,
                  failures=failures)
    output.write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8")
    return 0 if report["passed"] else 1


if __name__ == "__main__":
    raise SystemExit(main())
