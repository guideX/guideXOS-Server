#!/usr/bin/env python3
"""RECOVERY3-R3B1 guest milestones M1-M13 for the native task-memory lifecycle.

usage: r3b1-guest-evaluate.py <run-directory> <expected-kernel-sha256> [--cycles N] [--budget N]

Reads <run>/run-manifest.json, <run>/execution-summary.json (from
run-recovery3-qac-guest.py), <run>/output/serial.log and
<run>/output/qemu-debug.log, plus the post-run QAC census in
<run>/output/qac-after-status.txt. Writes <run>/r3b1-evaluation.json and exits
0 only when every milestone passes. Every value is parsed from guest serial
text that the kernel's lifecycle fixture printed; nothing is inferred from a
QMP acknowledgement or from the runner's own PASS alone.

The fixture never loads a task root into CR3 and never enters CPL3, so M10 and
the isolation fields describe software page-table validation only.
"""

import json
import pathlib
import re
import sys

WORDS_PER_PAGE = 512
PAGES_PER_CYCLE = 6          # A: code/data/stack, B: code/data/stack
FRAMES_PER_TASK = 7          # root + 3 private tables + 3 leaves
STALE_PER_CYCLE = 6
FAILURE_MARKERS = (
    "[PageFault]", "[GPF]", "[CPU-FATAL]", "[TLB] Unhandled", "[KERNEL] ERROR:",
    "[TASK-MEMORY] port=disabled", "[TASK-MEMORY] fixture=failed",
    "[TASK-MEMORY-R3B1] lifecycle=fail", "[BOOT-STACK] result=FAIL",
)
MAIN_LOOP = "[KERNEL] Entering main loop (waiting for input)..."


def fields(line):
    return dict(re.findall(r"([a-z0-9-]+)=([^\s]+)", line))


def hexval(value):
    try:
        return int(value, 16) if value.lower().startswith("0x") else int(value, 16)
    except (AttributeError, ValueError):
        return None


def main(argv):
    if len(argv) < 3:
        raise SystemExit(__doc__)
    run = pathlib.Path(argv[1]).resolve()
    expected_kernel = argv[2].upper()
    cycles = 4
    budget = 0x80
    rest = argv[3:]
    for i, arg in enumerate(rest):
        if arg == "--cycles":
            cycles = int(rest[i + 1])
        if arg == "--budget":
            budget = int(rest[i + 1], 0)

    def read(path):
        return path.read_text(encoding="utf-8", errors="replace") if path.exists() else ""

    summary = json.loads(read(run / "execution-summary.json") or "{}")
    serial = read(run / "output" / "serial.log")
    debug = read(run / "output" / "qemu-debug.log")
    after = read(run / "output" / "qac-after-status.txt")

    r3b1 = [l for l in serial.splitlines() if l.startswith("[TASK-MEMORY-R3B1]")]
    port = [l for l in serial.splitlines() if l.startswith("[TASK-MEMORY] port=ready")]
    life = next((fields(l) for l in r3b1 if " lifecycle=" in l), {})
    own = next((fields(l) for l in r3b1 if " ownership=" in l), {})
    stale = next((fields(l) for l in r3b1 if " stale=" in l), {})
    ordered = bool(r3b1 and port) and serial.find(r3b1[-1]) < serial.find(port[0])
    task_a = hexval(life.get("task-a", ""))
    task_b = hexval(life.get("task-b", ""))
    sentinel = hexval(life.get("sentinel", ""))
    words = hexval(own.get("pattern-words", ""))
    scrubbed = hexval(own.get("scrubbed-frames", ""))
    reused = hexval(own.get("reused-by-b", ""))
    refusals = hexval(stale.get("stale-refusals", ""))
    budget_frames = hexval(stale.get("budget-frames", ""))
    filled = hexval(stale.get("budget-filled", ""))
    done = hexval(life.get("cycles", ""))
    port_fields = fields(port[0]) if port else {}
    artifacts = summary.get("artifactSha256", {})
    failures_seen = [m for m in FAILURE_MARKERS if m in serial]
    resets = debug.count("CPU Reset")
    reset_baseline = next((e.get("detail") for e in summary.get("events", [])
                           if e.get("event") == "reset-baseline"), None)

    m = {}
    m["M1"] = (artifacts.get("kernel", "").upper() == expected_kernel and
               port_fields.get("frames") == "0x00000200" and
               "kernel-root=unchanged cr3-loaded=no cpl3=disabled user-execution=none" in (port[0] if port else "") and
               "[PRIV] foundation=valid" in serial and ordered)
    m["M2"] = task_a is not None and task_a >= 0x4E000001 and sentinel is not None and task_a != sentinel
    m["M3"] = own.get("ownership") == "verified"
    m["M4"] = own.get("contents") == "verified" and words == cycles * PAGES_PER_CYCLE * WORDS_PER_PAGE
    m["M5"] = life.get("lifecycle") == "pass" and life.get("status") == "ok" and done == cycles
    m["M6"] = own.get("quiesced") == "root-inactive"
    m["M7"] = own.get("reclaimed") == "free-and-zero" and scrubbed == cycles * FRAMES_PER_TASK
    m["M8"] = task_b is not None and task_a is not None and task_b > task_a
    m["M9"] = m["M3"] and reused is not None and reused > 0
    m["M10"] = stale.get("stale") == "rejected" and refusals == cycles * STALE_PER_CYCLE
    m["M11"] = (done == cycles and stale.get("budget") == "enforced" and budget_frames == budget and
                filled == budget and stale.get("incomplete-startup") == "reclaimed" and
                stale.get("sentinel") == "intact" and stale.get("accounting") == "baseline" and
                stale.get("kernel-root") == "unchanged")
    m["M12"] = (not failures_seen and MAIN_LOOP in serial and "[BOOT-STACK] result=PASS" in serial and
                summary.get("failure") is None and reset_baseline is not None and
                resets == int(reset_baseline))
    m["M13"] = (summary.get("qacReservationReleased") is True and summary.get("qacCliExitCode") == 0 and
                re.search(r"QEMU processes:\s*0\b", after) is not None and
                re.search(r"Managed sessions:\s*0;", after) is not None and summary.get("result") == "PASS")

    evaluation = {
        "schema": "GUIDEXOS_DOTNET_RECOVERY3_R3B1_EVALUATION_V1",
        "expectedKernelSha256": expected_kernel,
        "observedKernelSha256": artifacts.get("kernel"),
        "cycles": cycles,
        "budgetFrames": budget,
        "r3b1Lines": r3b1,
        "portLine": port[0] if port else None,
        "failureMarkers": failures_seen,
        "cpuResets": resets,
        "resetBaseline": reset_baseline,
        "milestones": m,
        "isolationScope": "software page-table walk; no CR3 load, no CPL3, no hardware fault evidence",
        "result": "PASS" if all(m.values()) else "FAIL",
    }
    (run / "r3b1-evaluation.json").write_text(json.dumps(evaluation, indent=2) + "\n", encoding="utf-8")
    for key, value in m.items():
        print(f"{key}={'PASS' if value else 'FAIL'}")
    print(f"R3B1_GUEST_EVALUATION={evaluation['result']}")
    return 0 if evaluation["result"] == "PASS" else 1


if __name__ == "__main__":
    sys.exit(main(sys.argv))
