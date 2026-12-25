"""Check authentic guest calendar jumps against CSPICE and DE440s."""
import hashlib
import json
from pathlib import Path
import re
import sys

import spiceypy as spice

ROOT = Path(__file__).resolve().parents[1]
LSK = ROOT / "sdk/samples/stellarnavigator/data/naif0012.tls"
LSK_SHA = "678e32bdb5a744117a467cd9601cd6b373f0e9bc9bbde1371d5eee39600a039b"
SPK_SHA = "c1c7feeab882263fc493a9d5a5b2ddd71b54826cdf65d8d17a76126b260a49f2"
NUMBER = r"[+-]?\d+\.\d+"
CALENDAR = re.compile(r"STELLAR_NAVIGATOR_CALENDAR event=date-jump utc=(\S+) "
                      r"et_tdb_s=(" + NUMBER + r") state=(\w+) conversion=(\w+) target_naif=(\d+)")
POSITION = re.compile(r"STELLAR_NAVIGATOR_EPHEMERIS status=available body=[^\r\n]+? "
                      r"target_naif=(\d+) [^\r\n]+? et_tdb_s=(" + NUMBER + r") "
                      r"frame=J2000_SSB units=km position_km=\((" + NUMBER + r"),(" +
                      NUMBER + r"),(" + NUMBER + r")\)")
REQUIRED = {
    "2000-01-01T12:00:00",
    "2016-12-31T23:59:59",
    "2016-12-31T23:59:60",
    "2017-01-01T00:00:00",
    "2026-12-31T23:59:59",
}
LEAP_SEQUENCE = [
    "2016-12-31T23:59:59",
    "2016-12-31T23:59:60",
    "2017-01-01T00:00:00",
]


def digest(path):
    h = hashlib.sha256()
    with path.open("rb") as f:
        for chunk in iter(lambda: f.read(1024 * 1024), b""):
            h.update(chunk)
    return h.hexdigest()


def main():
    spk, serial, output = map(Path, sys.argv[1:4])
    if digest(LSK) != LSK_SHA or digest(spk) != SPK_SHA:
        raise SystemExit("Unexpected CSPICE kernel identity")
    text = re.sub(r"\[KERNEL-HEARTBEAT\] ticks=[0-9A-Fa-f]+ source=PIT_IRQ0\r?\n",
                  "", serial.read_text(encoding="utf-8-sig", errors="replace"))
    failures, comparisons, seen = [], [], set()
    spice.furnsh(str(LSK))
    spice.furnsh(str(spk))
    try:
        for match in CALENDAR.finditer(text):
            utc, et, state, conversion, target = match.groups()
            if utc not in REQUIRED:
                continue
            seen.add(utc)
            expected = float(spice.str2et(utc.replace("T", " ") + " UTC"))
            error = abs(float(et)-expected)
            prior = list(POSITION.finditer(text, 0, match.start()))
            if not prior:
                failures.append(f"Missing position for {utc}")
                continue
            position = prior[-1]
            target_id, position_et, *xyz = position.groups()
            reference, _ = spice.spkpos(target, expected, "J2000", "NONE", "0")
            axes = [abs(float(a)-float(b)) for a, b in zip(xyz, reference)]
            comparisons.append(dict(utc=utc, expectedEt=expected, actualEt=float(et),
                                    errorSeconds=error, target=int(target), axisErrorKm=axes))
            if (error > 1e-6 or max(axes) > 0.0005 or target != target_id or
                    et != position_et or state != "paused" or conversion != "valid"):
                failures.append(f"Calendar or position mismatch for {utc}")
    finally:
        spice.kclear()
    if REQUIRED - seen:
        failures.append(f"Missing jumps: {sorted(REQUIRED - seen)}")
    sequence = {item["utc"]: item["expectedEt"] for item in comparisons}
    leap_deltas = [sequence[b] - sequence[a]
                   for a, b in zip(LEAP_SEQUENCE, LEAP_SEQUENCE[1:])
                   if a in sequence and b in sequence]
    if len(leap_deltas) != len(LEAP_SEQUENCE) - 1 or any(abs(delta - 1.0) > 1e-9 for delta in leap_deltas):
        failures.append(f"Unexpected CSPICE ET progression across leap second: {leap_deltas}")
    report = dict(passed=not failures, toolkit=spice.tkvrsn("TOOLKIT"), lskSha256=LSK_SHA,
                  spkSha256=SPK_SHA, toleranceSeconds=1e-6, toleranceKm=0.0005,
                  requiredUtc=sorted(REQUIRED), leapSequence=LEAP_SEQUENCE,
                  leapEtDeltasSeconds=leap_deltas, comparisons=comparisons, failures=failures)
    output.write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8")
    return 0 if report["passed"] else 1


if __name__ == "__main__":
    raise SystemExit(main())
