#!/usr/bin/env python3
"""RECOVERY3-R3B3 guest milestones: R3B2's M1-M15 plus the finalizer-worker stop.

usage: r3b3-guest-evaluate.py <run-directory> <expected-kernel-sha256>
                              <expected-ramdisk-sha256>

M16  the stop is reported exactly once and passed: worker joined through the
     gate, no worker slot left, GS base and allocation state unchanged.
M17  it ran where it must: after the arena session, before the launch result,
     and the kernel still reached its main loop.

Writes r3b3-evaluation.json; exits 0 only when every milestone passes. The
number of event slots still in use is recorded, not judged.
"""

import importlib.util
import json
import pathlib
import sys

spec = importlib.util.spec_from_file_location(
    "r3b2_evaluate", pathlib.Path(__file__).with_name("r3b2-guest-evaluate.py"))
r3b2 = importlib.util.module_from_spec(spec)
spec.loader.exec_module(r3b2)

TAG = "[TASK-ARENA-R3B3]"
EVENT_SLOTS = 8


def milestones(serial, debug, after, summary, expected_kernel, expected_ramdisk):
    m, failures = r3b2.milestones(serial, debug, after, summary, expected_kernel, expected_ramdisk)
    lines = [l for l in serial.splitlines() if TAG in l]
    stop = r3b2.fields(lines[0]) if len(lines) == 1 and lines[0].startswith(TAG + " worker-stop=") else {}
    events = r3b2.number(stop.get("events"))
    m["M16"] = (stop.get("worker-stop") == "pass" and stop.get("status") == "stopped" and
                stop.get("thread-state") == "unchanged" and r3b2.number(stop.get("workers")) == 0 and
                events is not None and events <= EVENT_SLOTS and stop.get("finalizers") == "never-run")
    positions = [serial.find(p) for p in (
        "[TASK-ARENA-R3B2] session=pass", TAG + " worker-stop=", "[C102-LAUNCH] result=success", r3b2.MAIN_LOOP)]
    m["M17"] = -1 not in positions and positions == sorted(positions)
    return m, failures, events


def main(argv):
    if len(argv) != 4:
        raise SystemExit(__doc__)
    run = pathlib.Path(argv[1]).resolve()

    def read(path):
        return path.read_text(encoding="utf-8", errors="replace") if path.exists() else ""

    serial = read(run / "output" / "serial.log")
    summary = json.loads(read(run / "execution-summary.json") or "{}")
    m, failures, events = milestones(serial, read(run / "output" / "qemu-debug.log"),
                                     read(run / "output" / "qac-after-status.txt"), summary,
                                     argv[2].upper(), argv[3].upper())
    m = {key: bool(value) for key, value in m.items()}
    result = "PASS" if all(m.values()) else "FAIL"
    (run / "r3b3-evaluation.json").write_text(json.dumps({
        "schema": "GUIDEXOS_DOTNET_RECOVERY3_R3B3_EVALUATION_V1",
        "expectedKernelSha256": argv[2].upper(),
        "expectedRamdiskSha256": argv[3].upper(),
        "observed": summary.get("artifactSha256"),
        "evidence": [l for l in serial.splitlines() if l.startswith((TAG, "[TASK-ARENA-R3B2]"))],
        "failureMarkers": failures,
        "eventSlotsInUse": events,
        "eventSlotCapacity": EVENT_SLOTS,
        "milestones": m,
        "result": result,
    }, indent=2) + "\n", encoding="utf-8")
    for key, value in m.items():
        print(f"{key}={'PASS' if value else 'FAIL'}")
    print(f"event slots in use: {events} of {EVENT_SLOTS}")
    print(f"R3B3_GUEST_EVALUATION={result}")
    return 0 if result == "PASS" else 1


if __name__ == "__main__":
    sys.exit(main(sys.argv))
