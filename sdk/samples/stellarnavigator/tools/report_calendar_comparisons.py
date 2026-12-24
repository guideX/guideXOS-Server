"""Collect native test comparisons against the pinned CSPICE fixture."""
import argparse
import json
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]

if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("log", type=Path)
    parser.add_argument("output", type=Path)
    args = parser.parse_args()
    reference = json.loads((ROOT / "data/calendar_reference.json").read_text(encoding="utf-8"))
    expected = {r["utc"]: r for r in reference["cases"] if r["supported"]}
    comparisons = []
    for line in args.log.read_text(encoding="utf-8-sig").splitlines():
        if not line.startswith("CALENDAR_COMPARE|"):
            continue
        _, utc, et, actual, error, round_trip = line.split("|")
        row = dict(utc=utc, expectedEt=float(et), actualEt=float(actual),
                   absoluteErrorSeconds=float(error), roundTripErrorSeconds=float(round_trip))
        if utc not in expected or row["expectedEt"] != expected[utc]["et"]:
            raise SystemExit(f"Unexpected reference: {utc}")
        if abs(row["actualEt"]-row["expectedEt"]) != row["absoluteErrorSeconds"]:
            raise SystemExit(f"Inconsistent error: {utc}")
        if max(row["absoluteErrorSeconds"], row["roundTripErrorSeconds"]) > 1e-6:
            raise SystemExit(f"Tolerance exceeded: {utc}")
        comparisons.append(row)
    if len(comparisons) != len(expected) or len({r["utc"] for r in comparisons}) != len(expected):
        raise SystemExit("Incomplete native comparisons")
    result = dict(passed=True, toleranceSeconds=1e-6, toolkit=reference["toolkit"],
                  spiceypy=reference["spiceypy"], lskSha256=reference["lskSha256"],
                  etZeroCspiceUtc=reference["etZeroUtc"], comparisons=comparisons,
                  rejected=[r for r in reference["cases"] if not r["supported"]])
    args.output.write_text(json.dumps(result, indent=2) + "\n", encoding="utf-8")
