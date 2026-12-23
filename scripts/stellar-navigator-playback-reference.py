"""Check published guest epochs and positions against the independent NAIF SPK."""

import argparse
import hashlib
import json
from pathlib import Path
import re
import statistics

import spiceypy as spice


NUMBER = r"([+-]?[0-9]+\.[0-9]+)"
POSITION = re.compile(
    r"STELLAR_NAVIGATOR_EPHEMERIS status=available .*? target_naif=(\d+)"
    r" .*? et_tdb_s=" + NUMBER + r" frame=J2000_SSB units=km position_km=\("
    + ",".join([NUMBER] * 3) + r"\)"
)
PLAYBACK = re.compile(
    r"STELLAR_NAVIGATOR_PLAYBACK (event=(?:frame|reset|launch) state=\w+"
    r" direction=\w+ rate=\d+ et_tdb_s=[+-]\d+\.\d+ origin=\d+"
    r" days_each=\d+ samples=\d+ ticks_ms=\d+ reason=\d+"
    r"(?: elapsed_ms=\d+ eval_ms=\d+ build_ms=\d+ discarded_ms=\d+)?)"
)
TOLERANCE_KM = 0.0005


def check_serial(serial):
    serial = re.sub(r"\[KERNEL-HEARTBEAT\] ticks=[0-9A-Fa-f]+ source=PIT_IRQ0\r?\n", "", serial)
    result = None
    comparisons, frames, failures = [], [], []
    forward, returns = {}, []
    for marker in re.finditer(r"STELLAR_NAVIGATOR_PLAYBACK event=(frame|reset|launch)\b", serial):
        record = PLAYBACK.match(serial, marker.start())
        if not record or (marker[1] == "frame" and "elapsed_ms=" not in record[1]):
            failures.append(f"Incomplete {marker[1]} record at serial offset {marker.start()}")
    for line in serial.splitlines():
        match = POSITION.search(line)
        if match:
            result = (int(match[1]), float(match[2]), tuple(map(float, match.groups()[2:])))
        match = PLAYBACK.search(line)
        if not match:
            continue
        fields = dict(field.split("=", 1) for field in match[1].split())
        event = fields["event"]
        if event not in ("frame", "reset", "launch"):
            continue
        epoch = float(fields["et_tdb_s"])
        if result is None or result[1] != epoch:
            failures.append(f"{event} at {epoch} lacks a matching position record")
            continue
        target, _, actual = result
        result = None
        if event in ("launch", "reset") and (target, epoch) != (399, 0.0):
            failures.append(f"{event} published target {target} at {epoch}")
        expected, _ = spice.spkpos(str(target), epoch, "J2000", "NONE", "0")
        delta = max(abs(got - want) for got, want in zip(actual, expected))
        comparisons.append(dict(event=event, target=target, et_tdb_s=epoch, max_axis_error_km=delta))
        if delta > TOLERANCE_KM:
            failures.append(f"NAIF {target} at {epoch} has an error of {delta} km")
        if event == "frame":
            frames.append(fields)
            key = (target, epoch)
            if fields["direction"] == "forward":
                forward[key] = actual
            elif key in forward:
                difference = max(abs(a - b) for a, b in zip(actual, forward[key]))
                returns.append(dict(target=target, et_tdb_s=epoch, max_axis_difference_km=difference))
                if difference > TOLERANCE_KM:
                    failures.append(f"Reverse return to {epoch} differs by {difference} km")
    if not frames:
        failures.append("No published playback frames")
    costs = {}
    for trail in sorted({(int(f["origin"]), int(f["days_each"])) for f in frames}):
        group = [f for f in frames if (int(f["origin"]), int(f["days_each"])) == trail]
        cost = {"frames": len(group)}
        for key in ("eval_ms", "build_ms"):
            values = [int(f[key]) for f in group]
            cost[key] = dict(median=statistics.median(values), max=max(values))
        costs[str(trail)] = cost
    return dict(passed=not failures, tolerance_km=TOLERANCE_KM, comparisons=comparisons,
                round_trips=returns, failures=failures, guest_timing=costs)


def main():
    parser = argparse.ArgumentParser()
    for name in ("spk", "serial", "report"):
        parser.add_argument(name, type=Path)
    args = parser.parse_args()
    if hashlib.sha256(args.spk.read_bytes()).hexdigest() != (
        "c1c7feeab882263fc493a9d5a5b2ddd71b54826cdf65d8d17a76126b260a49f2"
    ):
        raise SystemExit("Unexpected de440s.bsp SHA-256")
    spice.furnsh(str(args.spk))
    try:
        report = check_serial(args.serial.read_text(encoding="utf-8-sig", errors="replace"))
    finally:
        spice.kclear()
    args.report.write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8")
    return 0 if report["passed"] else 1


if __name__ == "__main__":
    raise SystemExit(main())
