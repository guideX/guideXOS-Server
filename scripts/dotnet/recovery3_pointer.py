"""RECOVERY3-R3A5: pure pointer-navigation and key-mapping logic for
run-recovery3-qac-guest.py, separated so it can be tested on synthetic serial
text without a guest (scripts/dotnet/test-recovery3-pointer.py).

Only guest serial evidence decides a pointer position: the kernel prints one
C138 report, in managed client coordinates, for every pointer step that lands
in the client area. Host input commands and QMP acknowledgments never count.
"""

import re

POINTER = r"^\[C138-NATIVE-INPUT\] kind=pointer-move x=([0-9A-Fa-f]+) y=([0-9A-Fa-f]+) result=PASS"
_POINTER = re.compile(POINTER, re.MULTILINE)

# Largest relative move the runner will request in one correction. The Notes
# client area is 480x360; anything larger means the position is not trusted.
MAX_MOVE = 1024
# PS/2 relative steps are split to this size; the kernel reports each step.
STEP = 40


class PointerError(RuntimeError):
    """Navigation cannot be trusted; the caller must not click."""


def pointer_reports(text, after):
    """All C138 reports that start at or after offset `after`, in order.

    `after` is the serial length captured just before the move was sent, so
    reports from earlier moves (history) are excluded."""
    return [(int(m.group(1), 16), int(m.group(2), 16)) for m in _POINTER.finditer(text, after)]


def split_steps(dx, dy, step=STEP):
    """Relative steps in send order: all x steps, then all y steps."""
    steps = []
    for axis, delta in (("x", dx), ("y", dy)):
        while delta != 0:
            part = max(-step, min(step, delta))
            steps.append((axis, part))
            delta -= part
    return steps


def plan_move(cursor, target, max_move=MAX_MOVE):
    """Delta from the settled guest cursor to the target, bounded."""
    dx, dy = target[0] - cursor[0], target[1] - cursor[1]
    if abs(dx) > max_move or abs(dy) > max_move:
        raise PointerError(f"refusing unbounded pointer move {dx},{dy} from {cursor} to {target}")
    return dx, dy


def within(position, target, tolerance=2):
    return (position is not None and abs(position[0] - target[0]) <= tolerance and
            abs(position[1] - target[1]) <= tolerance)


def settle_state(reports, expected, tolerance=2):
    """Classify the reports seen so far for one move.

    Returns ("none", None) before any report, ("pending", last) while the last
    report is not yet the expected end of the move, and ("final", last) once it
    is. With no expected end (calibration, start position unknown) the last
    report is final as soon as one exists; quiescence is the caller's job."""
    if not reports:
        return "none", None
    last = reports[-1]
    if expected is None or within(last, expected, tolerance):
        return "final", last
    return "pending", last


def settled_position(reports, expected, tolerance=2):
    """Final decision once reports have been quiet or the deadline passed.

    A missing final report (the last report is an intermediate step, or no
    report arrived at all) raises PointerError: the guest position is unknown,
    so the caller must neither steer from it nor click."""
    state, last = settle_state(reports, expected, tolerance)
    if state == "none":
        raise PointerError("no guest pointer report for the move")
    if state == "pending":
        raise PointerError(f"final pointer report missing: last report {last} is not the expected end {expected}")
    return last


QCODES = {" ": ("spc", False)}
QCODES.update({c: (c, False) for c in "abcdefghijklmnopqrstuvwxyz0123456789"})
QCODES.update({c.upper(): (c, True) for c in "abcdefghijklmnopqrstuvwxyz"})


def key_events(character):
    """QMP input events for one character; Shift-chords for capitals."""
    if character not in QCODES:
        raise ValueError(f"unsupported character {character!r}")
    code, shift = QCODES[character]
    key = lambda name, down: {"type": "key", "data": {"down": down, "key": {"type": "qcode", "data": name}}}
    events = [key(code, True), key(code, False)]
    if shift:
        events = [key("shift", True)] + events + [key("shift", False)]
    return events


def document_evidence_pattern(character):
    """Notes' R3A5 caret-relative document line for one key-char."""
    return r"^\[C102-MANAGED-OUTPUT\] R3A5-NOTES-DOC n=\d+ k=c v=%d r=\S+ a=\S+ f=[01] len=\d+ caret=\d+ pre=\[[^\]\r\n]*\]\r?$" % ord(character)
