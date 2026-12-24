#!/usr/bin/env python3
"""RECOVERY3-R3B2 guest milestones M1-M15 for the task-owned NativeAOT arena.

usage: r3b2-guest-evaluate.py <run-directory> <expected-kernel-sha256>
                              <expected-ramdisk-sha256>

Reads the runner's execution-summary.json, output/serial.log,
output/qemu-debug.log and output/qac-after-status.txt; writes
r3b2-evaluation.json; exits 0 only when every milestone passes. The kernel's
own verdict words are never enough: the arena base, owner and lease must agree
between the native owner's lines and the lines the NativeAOT runtime printed
itself, and the managed checksum is recomputed here from the task id. Serial
from a kernel without the managed arena binding (R3B1) fails M1 onwards.

Managed code runs in ring 0 on the kernel root. Nothing here is evidence of
CPL3, a CR3 switch, hardware isolation or a restartable runtime.
"""

import json
import pathlib
import re
import sys

ARENA_BYTES = 0x10000
ARENA_FRAMES = 16
TASK_FRAMES = 21          # root, 3 private tables, record page, 16 arena
FIXTURE_RETURN = 0x3B2
STALE_REFUSALS = 8
FAILURE_MARKERS = (
    "[PageFault]", "[GPF]", "[CPU-FATAL]", "[TLB] Unhandled", "[KERNEL] ERROR:", "FAIL_FAST",
    "phase=failfast", "[TASK-MEMORY] port=disabled", "[TASK-MEMORY] fixture=failed",
    "[TASK-MEMORY-R3B1] lifecycle=fail", "[TASK-ARENA-R3B2] begin=fail",
    "[TASK-ARENA-R3B2] session=fail", "[BOOT-STACK] result=FAIL",
)
MAIN_LOOP = "[KERNEL] Entering main loop (waiting for input)..."


def fields(line):
    return dict(re.findall(r"([A-Za-z0-9-]+)=([^\s]+)", line))


def number(value):
    try:
        return int(value, 16)
    except (TypeError, ValueError):
        return None


def expected_checksum(task):
    value = 2166136261
    for index in range(256):
        value = ((value ^ ((index * 7 + task) & 0xFF)) * 16777619) & 0xFFFFFFFF
    return value


def milestones(serial, debug, after, summary, expected_kernel, expected_ramdisk):
    lines = serial.splitlines()

    def one(prefix, key):
        found = [l for l in lines if l.startswith(prefix) and f" {key}=" in l]
        return fields(found[0]) if len(found) == 1 else {}

    tag = "[TASK-ARENA-R3B2]"
    begin, arena = one(tag, "begin"), one(tag, "arena-base")
    census, managed = one(tag, "census writable-image-pages"), one(tag, "managed-return")
    teardown, native, session = one(tag, "teardown references"), one(tag, "native-task"), one(tag, "session")
    runtime = one("[NATIVEAOT-HEAP] action=bind-task-arena", "action")
    initial = one("[NATIVEAOT-HEAP] action=initialize", "action")
    stats = [fields(l) for l in lines if l.startswith("[NATIVEAOT-HEAP-STAT] ")]
    last = stats[-1] if stats else {}
    positions = [serial.find(p) for p in (
        "[TASK-MEMORY-R3B1] lifecycle=pass", "[TASK-MEMORY] port=ready", tag + " begin=pass",
        "[NATIVEAOT-HEAP] action=bind-task-arena", "[NATIVEAOT-HEAP] action=initialize",
        "[C102-MANAGED-OUTPUT] C102-MANAGED-ENTRY", "[C102-MANAGED-OUTPUT] C102-MANAGED-PASS",
        tag + " managed-return=", tag + " session=pass", "[C102-LAUNCH] result=success", MAIN_LOOP)]
    ordered = -1 not in positions and positions == sorted(positions)

    base = number(arena.get("arena-base"))
    task = number(begin.get("task-a"))
    cursor, limit = number(managed.get("cursor")), number(managed.get("limit"))
    consumed = number(managed.get("consumed"))
    task_b, native_task = number(native.get("task-b")), number(native.get("native-task"))
    references = number(teardown.get("references"))
    artifacts = summary.get("artifactSha256", {})
    failures = [m for m in FAILURE_MARKERS if m in serial]
    baseline = next((e.get("detail") for e in summary.get("events", []) if e.get("event") == "reset-baseline"), None)
    known = base is not None and task is not None

    m = {}
    m["M1"] = (artifacts.get("kernel", "").upper() == expected_kernel and
               artifacts.get("ramdisk", "").upper() == expected_ramdisk and
               "[C102-LOADER] mapped ELF64 AMD64 ET_EXEC" in serial and
               "[TASK-MEMORY] port=ready" in serial and bool(begin) and ordered)
    m["M2"] = (begin.get("begin") == "pass" and task is not None and task >= 0x4E000001 and
               number(begin.get("sentinel")) not in (None, task) and
               number(begin.get("owned-frames")) == TASK_FRAMES and number(begin.get("budget-frames")) == 0x80)
    m["M3"] = (known and base % 4096 == 0 and number(arena.get("bytes")) == ARENA_BYTES and
               number(arena.get("frames")) == ARENA_FRAMES and number(arena.get("alignment")) == 4096)
    m["M4"] = arena.get("ownership") == "verified" and arena.get("zeroed") == "verified"
    m["M5"] = (known and arena.get("state") == "bound" and number(runtime.get("base")) == base and
               number(runtime.get("bytes")) == ARENA_BYTES and number(runtime.get("task")) == task and
               number(runtime.get("lease")) == number(arena.get("lease")) not in (None, 0) and
               runtime.get("image-arena") == "none" and number(initial.get("base")) == base)
    m["M6"] = (serial.count("[C102-MANAGED-OUTPUT] C102-MANAGED-ENTRY") == 1 and
               serial.count("[C102-MANAGED-OUTPUT] C102-MANAGED-PASS") == 1 and
               managed.get("context") == "kernel-trusted")
    m["M7"] = (known and cursor is not None and limit == base + ARENA_BYTES and base < cursor <= limit and
               consumed == cursor - base and last.get("phase") == "return" and
               number(last.get("base")) == base and number(last.get("cursor")) == cursor and
               number(last.get("arrayAllocations")) not in (None, 0) and
               all(s.get("context") == "arena" for s in stats))
    m["M8"] = (known and number(managed.get("managed-return")) == FIXTURE_RETURN and
               managed.get("managed") == "verified" and number(managed.get("objects")) == 2 and
               number(managed.get("checksum")) == expected_checksum(task))
    m["M9"] = (managed.get("returned") == "yes" and managed.get("transition-frames") == "balanced" and
               "[C102-LAUNCH] result=success" in serial)
    m["M10"] = (teardown.get("unbind") == "arena-referenced" and teardown.get("destroy") == "arena-in-use" and
                teardown.get("runtime-shutdown") == "unsupported" and references not in (None, 0) and
                number(census.get("image")) not in (None, 0) and number(census.get("tls")) not in (None, 0))
    # Reclaimed only if safe: the managed arena is retained, the never-bound one is reclaimed.
    m["M11"] = (teardown.get("managed-arena") == "retained" and
                number(teardown.get("retained-frames")) == TASK_FRAMES and
                native.get("native-arena") == "reclaimed-free-and-zero")
    m["M12"] = (native.get("b-arena") == "fresh-and-zero" and native.get("b-managed-execution") == "none" and
                None not in (task, native_task, task_b) and task < native_task < task_b and
                number(native.get("reused-by-b")) == ARENA_FRAMES)
    m["M13"] = (number(native.get("stale-refusals")) == STALE_REFUSALS and native.get("budget") == "enforced" and
                native.get("sentinel") == "intact" and native.get("kernel-root") == "unchanged" and
                session.get("session") == "pass" and session.get("status") == "ok")
    m["M14"] = (not failures and "[BOOT-STACK] result=PASS" in serial and baseline is not None and
                debug.count("CPU Reset") == int(baseline))
    m["M15"] = (MAIN_LOOP in serial and summary.get("result") == "PASS" and summary.get("failure") is None and
                summary.get("qacReservationReleased") is True and summary.get("qacCliExitCode") == 0 and
                re.search(r"QEMU processes:\s*0\b", after) is not None and
                re.search(r"Managed sessions:\s*0;", after) is not None)
    return m, failures


def main(argv):
    if len(argv) != 4:
        raise SystemExit(__doc__)
    run = pathlib.Path(argv[1]).resolve()

    def read(path):
        return path.read_text(encoding="utf-8", errors="replace") if path.exists() else ""

    serial = read(run / "output" / "serial.log")
    summary = json.loads(read(run / "execution-summary.json") or "{}")
    m, failures = milestones(serial, read(run / "output" / "qemu-debug.log"),
                             read(run / "output" / "qac-after-status.txt"), summary,
                             argv[2].upper(), argv[3].upper())
    m = {key: bool(value) for key, value in m.items()}
    result = "PASS" if all(m.values()) else "FAIL"
    evaluation = {
        "schema": "GUIDEXOS_DOTNET_RECOVERY3_R3B2_EVALUATION_V1",
        "expectedKernelSha256": argv[2].upper(),
        "expectedRamdiskSha256": argv[3].upper(),
        "observed": summary.get("artifactSha256"),
        "evidence": [l for l in serial.splitlines()
                     if l.startswith(("[TASK-ARENA-R3B2]", "[NATIVEAOT-HEAP", "[C102-MANAGED-OUTPUT]"))],
        "failureMarkers": failures,
        "milestones": m,
        "primaryGoalM5toM8": all(m[k] for k in ("M5", "M6", "M7", "M8")),
        "executionContext": "ring 0, kernel root, software ownership only",
        "result": result,
    }
    (run / "r3b2-evaluation.json").write_text(json.dumps(evaluation, indent=2) + "\n", encoding="utf-8")
    for key, value in m.items():
        print(f"{key}={'PASS' if value else 'FAIL'}")
    print(f"R3B2_GUEST_EVALUATION={result}")
    return 0 if result == "PASS" else 1


if __name__ == "__main__":
    sys.exit(main(sys.argv))
