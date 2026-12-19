#!/usr/bin/env python3
"""RECOVERY3-R3A5: synthetic checks of recovery3_pointer.py (no guest).

Prints one line per failure and a final summary line:
  R3A5-POINTER-RUNNER cases=N failures=F result=PASS|FAIL
"""

import pathlib
import re
import sys

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parent))
import recovery3_pointer as rp  # noqa: E402

cases = failures = 0


def check(name, condition):
    global cases, failures
    cases += 1
    if not condition:
        failures += 1
        print(f"R3A5-POINTER-RUNNER FAIL {name}")


def raises(body):
    try:
        body()
    except rp.PointerError:
        return True
    return False


def report(x, y):
    return f"[C138-NATIVE-INPUT] kind=pointer-move x={x:08X} y={y:08X} result=PASS\n"


# The R3A4 guest's recorded reports (hex values from its serial log).
calibration = report(0x12D, 0x9C) + report(0x12D, 0x9D)
serial = "[KERNEL] Entering main loop (waiting for input)...\n" + calibration
check("calibration uses the settled (last) report, not the first",
      rp.settled_position(rp.pointer_reports(serial, 0), None) == (301, 157))

# One correction from the settled calibration: x steps then y steps, each
# reported inside the client area, interleaved with unrelated guest output.
after = len(serial)
dx, dy = rp.plan_move((301, 157), (100, 100))
check("plan from settled calibration", (dx, dy) == (-201, -57))
check("steps are ordered x then y and bounded to 40",
      rp.split_steps(dx, dy) == [("x", -40)] * 5 + [("x", -1), ("y", -40), ("y", -17)])
move = ("[C102-MANAGED-OUTPUT] C149-NOTES-TIPS dispatch=runtime-current visible=true rendered=true result=PASS\n" +
        report(261, 157) + report(221, 157) + "[NATIVEAOT-HEAP] action=preserve\n" + report(181, 157) +
        report(141, 157) + report(101, 157) + report(100, 157) + report(100, 117) + report(100, 100))
serial += move
expected = (301 + dx, 157 + dy)
reports = rp.pointer_reports(serial, after)
check("multi-step reports are returned in order", reports[0] == (261, 157) and reports[-1] == (100, 100) and len(reports) == 8)
check("historical calibration reports are excluded", (301, 157) not in reports and (301, 156) not in reports)
check("final settled coordinate is the expected end", rp.settled_position(reports, expected) == (100, 100))
check("first report is only pending, never final", rp.settle_state(reports[:1], expected) == ("pending", (261, 157)))
check("settled on target allows the click", rp.within(rp.settled_position(reports, expected), (100, 100)))
check("no further correction once on target", rp.within((100, 101), (100, 100)) and not rp.within((100, 103), (100, 100)))

# The R3A4 failure: steering from the FIRST report overshoots out of the window.
first = reports[0]
check("R3A4 defect reproduced: first-report steering plans a second large move",
      rp.plan_move(first, (100, 100)) == (-161, -57))

# Missing final report: the last step left the client area (no report), so the
# last report is an intermediate. Must fail closed; no click, no steering.
partial = report(261, 157) + report(221, 157) + report(181, 157)
check("missing final report fails safely",
      raises(lambda: rp.settled_position(rp.pointer_reports(partial, 0), (100, 100))))
check("no report at all fails safely (timeout path)",
      raises(lambda: rp.settled_position(rp.pointer_reports("[KERNEL] idle\n", 0), (100, 100))))
check("no report at all fails safely during calibration",
      raises(lambda: rp.settled_position([], None)))
check("divergent final position fails safely",
      raises(lambda: rp.settled_position([(140, 100)], (100, 100))))

# Movement is bounded.
check("unbounded move refused", raises(lambda: rp.plan_move((0, 0), (5000, 10))))
check("bounded move accepted", rp.plan_move((10, 10), (1000, 300)) == (990, 290))

# Host input commands and QMP acknowledgments are never guest evidence.
qmp_ack = '{"return": {}, "id": 7}\n{"execute":"input-send-event","arguments":{"events":[{"type":"rel","data":{"axis":"x","value":-40}}]}}\n'
check("QMP acknowledgments are not pointer reports", rp.pointer_reports(qmp_ack, 0) == [])
check("kernel key delivery is not a pointer report",
      rp.pointer_reports("[C116-NATIVE-INPUT] kind=key-char value=00000052 shift=00000001 result=PASS\n", 0) == [])
check("an IGNORED pointer line is not a report",
      rp.pointer_reports("[C138-NATIVE-INPUT] kind=pointer-move x=00000064 y=00000064 result=IGNORED\n", 0) == [])
check("a pointer line not at line start is not a report",
      rp.pointer_reports("echo [C138-NATIVE-INPUT] kind=pointer-move x=00000064 y=00000064 result=PASS\n", 0) == [])

# Keys: capitals are Shift chords; the document pattern accepts only Notes' line.
r = rp.key_events("R")
check("capital is a Shift chord", [e["data"]["key"]["data"] for e in r] == ["shift", "r", "r", "shift"] and
      [e["data"]["down"] for e in r] == [True, True, False, False])
check("lower case has no Shift", [e["data"]["key"]["data"] for e in rp.key_events("r")] == ["r", "r"])
check("space is spc", rp.key_events(" ")[0]["data"]["key"]["data"] == "spc")
check("unsupported character refused", not all(c in rp.QCODES for c in "R3A5!"))
check("all of the R3A5 text is supported", all(c in rp.QCODES for c in "R3A5 Notes Input"))
line = "[C102-MANAGED-OUTPUT] R3A5-NOTES-DOC n=1 k=c v=82 r=changed a=doc f=1 len=96 caret=16 pre=[Line 00.Line 01R]"
check("document evidence pattern matches Notes' line", re.search(rp.document_evidence_pattern("R"), line, re.M) is not None)
check("document evidence pattern is per character", re.search(rp.document_evidence_pattern("r"), line, re.M) is None)
check("kernel delivery is not document evidence",
      re.search(rp.document_evidence_pattern("R"), "[C116-NATIVE-INPUT] kind=key-char value=00000052 shift=00000001 result=PASS", re.M) is None)

# The runner's own wait_pointer_settled, extracted from its source and run
# against a simulated serial log whose reports arrive over time.
import ast  # noqa: E402
import time  # noqa: E402

runner_path = pathlib.Path(__file__).resolve().parent / "run-recovery3-qac-guest.py"
tree = ast.parse(runner_path.read_text(encoding="utf-8"))
function = next(n for n in tree.body if isinstance(n, ast.FunctionDef) and n.name == "wait_pointer_settled")


class FakeProcess:
    returncode = None

    def poll(self):
        return None


def run_settle(timeline, expected, timeout=3.0, quiet=0.4):
    """timeline: [(seconds_after_start, text_appended)]."""
    begin = time.monotonic()
    prefix = "[KERNEL] old\n" + report(1, 1)

    def serial_text():
        elapsed = time.monotonic() - begin
        return prefix + "".join(t for at, t in timeline if at <= elapsed)

    def require(condition, message):
        if not condition:
            raise RuntimeError(message)

    scope = {"time": time, "rp": rp, "serial_text": serial_text, "check_failures": lambda text: None,
             "require": require, "qac_process": FakeProcess(), "milestones": {}, "note": lambda *a: None,
             "utc_now": lambda: "now"}
    exec(compile(ast.Module(body=[function], type_ignores=[]), str(runner_path), "exec"), scope)
    return scope["wait_pointer_settled"]("synthetic", len(prefix), timeout, quiet, expected)


steps = [(0.1 * (i + 1), report(x, y)) for i, (x, y) in enumerate(
    [(261, 157), (221, 157), (181, 157), (141, 157), (101, 157), (100, 157), (100, 117), (100, 100)])]
position, count = run_settle(steps, (100, 100))
check("runner settles on the final report of a multi-step move", position == (100, 100) and count == 8)
check("runner excludes reports before the move (history)", count == 8)
# A guest lagging longer than the quiet window: the intermediate report must
# not be accepted while the expected end has not arrived.
lagging = [(0.1, report(261, 157)), (1.2, report(100, 157)), (1.3, report(100, 100))]
position, count = run_settle(lagging, (100, 100), timeout=4.0, quiet=0.3)
check("runner does not settle on an intermediate report when the guest lags", position == (100, 100) and count == 3)
check("runner fails closed when the final report never arrives",
      raises(lambda: run_settle([(0.1, report(261, 157)), (0.2, report(221, 157))], (100, 100), timeout=1.5)))
check("runner fails closed when no report arrives", raises(lambda: run_settle([], (100, 100), timeout=1.0)))
position, _ = run_settle([(0.1, report(301, 156)), (0.2, report(301, 157))], None)
check("runner calibration settles on the last report", position == (301, 157))

print(f"R3A5-POINTER-RUNNER cases={cases} failures={failures} result={'PASS' if failures == 0 else 'FAIL'}")
raise SystemExit(0 if failures == 0 else 1)
