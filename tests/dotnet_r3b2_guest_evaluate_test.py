#!/usr/bin/env python3
"""Offline rehearsal of scripts/dotnet/r3b2-guest-evaluate.py.

usage: dotnet_r3b2_guest_evaluate_test.py [<R3B1 run directory>]

A synthetic serial log in the kernel's and runtime's line formats must pass
every milestone; one altered fact at a time must fail the milestone that owns
it; and the real R3B1 serial must fail, because it has no managed binding.
The synthetic log only tests the evaluator. It is not guest evidence.
"""

import importlib.util
import json
import pathlib
import sys

ROOT = pathlib.Path(__file__).resolve().parents[1]
spec = importlib.util.spec_from_file_location("evaluate", ROOT / "scripts/dotnet/r3b2-guest-evaluate.py")
ev = importlib.util.module_from_spec(spec)
spec.loader.exec_module(ev)

KERNEL, RAMDISK = "A" * 64, "B" * 64
TASK = 0x4E000011
BASE = 0x2895000
CURSOR = BASE + 0x1FF0
STAT = ("[NATIVEAOT-HEAP-STAT] phase={phase} seq=0000000000000004 enters=0000000000000002 "
        "returns=0000000000000002 context=arena base={base:016X} capacity=0000000000010000 cursor={cursor:016X} "
        "consumed=0000000000001FF0 remaining=000000000000E010 highWater=0000000000001FF0 "
        "arrayAllocations=0000000000000007 outOfMemory=0000000000000000")
SERIAL = "\n".join([
    "[TASK-MEMORY-R3B1] lifecycle=pass status=ok cycles=0x00000004",
    "[TASK-MEMORY] port=ready arena-virtual=0x0000000002890000",
    "[C102-LOADER] mapped ELF64 AMD64 ET_EXEC segments=00000007",
    f"[TASK-ARENA-R3B2] begin=pass status=ok task-a=0x{TASK:08X} slot=0x00000001 generation=0x0000000A "
    "sentinel=0x4E000010 owned-frames=0x00000015 budget-frames=0x00000080",
    f"[TASK-ARENA-R3B2] arena-base=0x{BASE:016X} task-virtual=0x0000008000100000 physical=0x0000000032F5E000 "
    "bytes=0x0000000000010000 frames=0x00000010 alignment=0x00001000 lease=0x00000001 ownership=verified "
    "zeroed=verified state=bound",
    f"[NATIVEAOT-HEAP] action=bind-task-arena task={TASK:016X} lease=0000000000000001 base={BASE:016X} "
    "bytes=0000000000010000 image-arena=none",
    f"[NATIVEAOT-HEAP] action=initialize count=0000000000000001 base={BASE:016X} bytes=0000000000010000",
    STAT.format(phase="enter", base=BASE, cursor=BASE),
    "[C102-MANAGED-OUTPUT] C102-MANAGED-ENTRY",
    "[C102-MANAGED-OUTPUT] C102-MANAGED-PASS",
    STAT.format(phase="return", base=BASE, cursor=CURSOR),
    "[TASK-ARENA-R3B2] census writable-image-pages=0x00000024 image=0x00000008 tls=0x00000002 fls=0x00000000",
    f"[TASK-ARENA-R3B2] managed-return=0x000003B2 returned=yes transition-frames=balanced cursor=0x{CURSOR:016X} "
    f"limit=0x{BASE + 0x10000:016X} managed=verified objects=0x00000002 consumed=0x00001FF0 "
    f"checksum=0x{ev.expected_checksum(TASK):08X} context=kernel-trusted",
    "[TASK-ARENA-R3B2] teardown references=0x0000000A runtime-shutdown=unsupported unbind=arena-referenced "
    "destroy=arena-in-use managed-arena=retained retained-frames=0x00000015",
    f"[TASK-ARENA-R3B2] native-task=0x{TASK + 1:08X} native-arena=reclaimed-free-and-zero task-b=0x{TASK + 2:08X} "
    "b-arena=fresh-and-zero reused-by-b=0x00000010 b-managed-execution=none stale-refusals=0x00000008 "
    "budget=enforced sentinel=intact kernel-root=unchanged",
    f"[TASK-ARENA-R3B2] session=pass status=ok failed-check=0x00000000 task-a=0x{TASK:08X} "
    "isolation=software-ownership cr3-loaded=no cpl3=disabled",
    "[C102-LAUNCH] result=success managedReturn=00000000",
    "[BOOT-STACK] result=PASS size=0x0000000000100000",
    ev.MAIN_LOOP, ""])
SUMMARY = {"artifactSha256": {"kernel": KERNEL, "ramdisk": RAMDISK}, "result": "PASS", "failure": None,
           "qacReservationReleased": True, "qacCliExitCode": 0,
           "events": [{"event": "reset-baseline", "detail": "1"}]}
AFTER = "Coordinator: Online\nQEMU processes: 0 (0 foreign)\nManaged sessions: 0; queued: 0; blocked: 0\n"
DEBUG = "CPU Reset (CPU 0)\n"

CASES = [
    ("M2", "begin=pass", "begin=fail"), ("M2", "owned-frames=0x00000015", "owned-frames=0x00000014"),
    ("M3", "frames=0x00000010 alignment", "frames=0x0000000F alignment"),
    ("M4", "zeroed=verified", "zeroed=unverified"), ("M4", "ownership=verified", "ownership=unverified"),
    ("M5", "image-arena=none", "image-arena=present"), ("M5", f"bind-task-arena task={TASK:016X}", f"bind-task-arena task={TASK - 1:016X}"),
    ("M5", "lease=0000000000000001", "lease=0000000000000002"), ("M5", f"count=0000000000000001 base={BASE:016X}", f"count=0000000000000001 base={BASE + 4096:016X}"),
    ("M5", "state=bound", "state=none"),
    ("M6", "[C102-MANAGED-OUTPUT] C102-MANAGED-ENTRY\n", ""), ("M6", "[C102-MANAGED-OUTPUT] C102-MANAGED-PASS\n", ""),
    ("M7", "phase=enter seq=0000000000000004 enters=0000000000000002 returns=0000000000000002 context=arena", "phase=enter context=foreign"),
    ("M7", "consumed=0x00001FF0", "consumed=0x00001FE0"), ("M7", f"limit=0x{BASE + 0x10000:016X}", f"limit=0x{BASE + 0x20000:016X}"),
    ("M8", "managed-return=0x000003B2", "managed-return=0x00000000"), ("M8", f"checksum=0x{ev.expected_checksum(TASK):08X}", f"checksum=0x{ev.expected_checksum(TASK + 1):08X}"),
    ("M8", "managed=verified", "managed=unverified"), ("M9", "transition-frames=balanced", "transition-frames=live"),
    ("M10", "destroy=arena-in-use", "destroy=ok"), ("M10", "unbind=arena-referenced", "unbind=ok"),
    ("M10", "runtime-shutdown=unsupported", "runtime-shutdown=completed"),
    ("M11", "managed-arena=retained", "managed-arena=reclaimed"), ("M11", "native-arena=reclaimed-free-and-zero", "native-arena=unverified"),
    ("M12", "b-arena=fresh-and-zero", "b-arena=unverified"), ("M12", f"task-b=0x{TASK + 2:08X}", f"task-b=0x{TASK:08X}"),
    ("M13", "stale-refusals=0x00000008", "stale-refusals=0x00000007"), ("M13", "sentinel=intact", "sentinel=damaged"),
    ("M13", "session=pass", "session=fail"), ("M14", "[BOOT-STACK] result=PASS", "[PageFault] x"),
    ("M15", ev.MAIN_LOOP, ""),
]

checks = failures = 0


def expect(condition, label):
    global checks, failures
    checks += 1
    if not condition:
        failures += 1
        print(f"FAIL: {label}")


def run(serial=SERIAL, debug=DEBUG, after=AFTER, summary=SUMMARY):
    return {k: bool(v) for k, v in ev.milestones(serial, debug, after, summary, KERNEL, RAMDISK)[0].items()}


good = run()
expect(len(good) == 15 and all(good.values()), f"complete synthetic run passes {[k for k, v in good.items() if not v]}")
for milestone, old, new in CASES:
    expect(SERIAL.count(old) == 1, f"case text unique: {old}")
    expect(not run(SERIAL.replace(old, new))[milestone], f"{milestone} fails when '{old}' becomes '{new}'")
expect(not run(summary={**SUMMARY, "artifactSha256": {"kernel": RAMDISK, "ramdisk": RAMDISK}})["M1"], "wrong kernel fails M1")
expect(not run(debug=DEBUG * 2)["M14"], "extra CPU reset fails M14")
expect(not run(after=AFTER.replace("processes: 0", "processes: 1"))["M15"], "leftover QEMU fails M15")
expect(not run(summary={**SUMMARY, "qacReservationReleased": False})["M15"], "held reservation fails M15")
expect(not any(run("", "", "", {}).values()), "no evidence passes nothing")
if len(sys.argv) > 1:
    old = pathlib.Path(sys.argv[1])
    serial = (old / "output/serial.log").read_text(encoding="utf-8", errors="replace")
    summary = json.loads((old / "execution-summary.json").read_text(encoding="utf-8"))
    m, _ = ev.milestones(serial, (old / "output/qemu-debug.log").read_text(errors="replace"),
                         (old / "output/qac-after-status.txt").read_text(errors="replace"), summary,
                         summary["artifactSha256"]["kernel"], summary["artifactSha256"]["ramdisk"])
    expect("[TASK-MEMORY-R3B1] lifecycle=pass" in serial, "the R3B1 log is the real one")
    expect(not any(m[f"M{i}"] for i in range(1, 14)), "real R3B1 evidence fails M1-M13")
print(f"R3B2_EVALUATOR_REHEARSAL checks={checks} failures={failures}")
sys.exit(1 if failures else 0)
