#!/usr/bin/env python3
"""Offline rehearsal of scripts/dotnet/r3b3-guest-evaluate.py.

usage: dotnet_r3b3_guest_evaluate_test.py <R3B2 guest run directory>

Takes the real R3B2 guest evidence, which must fail M16 and M17 only, and adds
the stop line: that must pass everything, and each altered fact must fail.
The altered logs only test the evaluator. They are not guest evidence.
"""

import importlib.util
import json
import pathlib
import sys

ROOT = pathlib.Path(__file__).resolve().parents[1]
spec = importlib.util.spec_from_file_location("evaluate", ROOT / "scripts/dotnet/r3b3-guest-evaluate.py")
ev = importlib.util.module_from_spec(spec)
spec.loader.exec_module(ev)

run_dir = pathlib.Path(sys.argv[1])
REAL = (run_dir / "output/serial.log").read_text(encoding="utf-8", errors="replace")
DEBUG = (run_dir / "output/qemu-debug.log").read_text(errors="replace")
AFTER = (run_dir / "output/qac-after-status.txt").read_text(errors="replace")
SUMMARY = json.loads((run_dir / "execution-summary.json").read_text(encoding="utf-8"))
SHA = SUMMARY["artifactSha256"]
STOP = ("[TASK-ARENA-R3B3] worker-stop=pass status=stopped thread-state=unchanged workers=0x00000000 "
        "events=0x00000008 finalizers=never-run")
LAUNCH = next(l for l in REAL.splitlines() if l.startswith("[C102-LAUNCH] result=success"))
GOOD = REAL.replace(LAUNCH, STOP + "\n" + LAUNCH)

checks = failures = 0


def failed(serial, kernel=SHA["kernel"]):
    m = ev.milestones(serial, DEBUG, AFTER, SUMMARY, kernel, SHA["ramdisk"])[0]
    return {k for k, v in m.items() if not v}


def expect(condition, label):
    global checks, failures
    checks += 1
    if not condition:
        failures += 1
        print(f"FAIL: {label}")


expect(ev.TAG not in REAL and REAL.count(LAUNCH) == 1, "the source is a real log without the stop")
expect(failed(REAL) == {"M16", "M17"}, "real R3B2 evidence fails exactly M16 and M17")
expect(failed(GOOD) == set(), f"complete run passes {failed(GOOD)}")
for old, new in [("worker-stop=pass", "worker-stop=fail"), ("status=stopped", "status=join-timed-out"),
                 ("status=stopped", "status=already-stopped"), ("thread-state=unchanged", "thread-state=changed"),
                 ("workers=0x00000000", "workers=0x00000001"), ("events=0x00000008", "events=0x00000009"),
                 (" events=0x00000008", ""), ("finalizers=never-run", "finalizers=ran")]:
    expect(STOP.count(old) == 1 and "M16" in failed(GOOD.replace(STOP, STOP.replace(old, new))), f"'{new}' fails M16")
expect("M16" in failed(GOOD.replace(STOP, STOP + "\n" + STOP)), "a repeated stop fails M16")
expect("M17" in failed(REAL.replace(LAUNCH, LAUNCH + "\n" + STOP)), "a stop after the launch result fails M17")
expect("M17" in failed(STOP + "\n" + REAL), "a stop before the session fails M17")
expect("M17" in failed(GOOD.replace(ev.r3b2.MAIN_LOOP, "")), "no main loop fails M17")
expect("M1" in failed(GOOD, "0" * 64), "another kernel fails M1")
expect("M14" in failed(GOOD + "\n[PageFault] x"), "a fault after the stop fails M14")
print(f"R3B3_EVALUATOR_REHEARSAL checks={checks} failures={failures}")
sys.exit(1 if failures else 0)
