"""Validate a recorded QAC evidence envelope. This does not grant admission."""

from datetime import datetime


def instant(value):
    return datetime.fromisoformat(value.replace("Z", "+00:00"))


def validate(run):
    """Return all known reasons an envelope cannot support exclusive acceptance."""
    errors = []
    grant = run.get("grant") or {}
    if grant.get("state") != "Granted" or grant.get("project") != "guideXOSServer" or grant.get("mode") != "acceptance":
        errors.append("missing or invalid grant")
    if not grant.get("id") or grant.get("id") != run.get("reservation"):
        errors.append("reservation mismatch")
    if run.get("historical") or not run.get("current_run"):
        errors.append("historical or unbound evidence")
    child = run.get("child") or {}
    if not all(child.get(k) for k in ("pid", "start", "executable", "parent")):
        errors.append("incomplete process identity")
    if child.get("parent") != grant.get("owner_pid") or not grant.get("owner_pid"):
        errors.append("unassociated child")
    if run.get("registered") != child or not child:
        errors.append("registered identity mismatch")
    if run.get("qmp_pid") != child.get("pid") or not run.get("qmp_pid"):
        errors.append("QMP owner mismatch")
    if run.get("degraded") is not False or run.get("conflict") is not False:
        errors.append("degraded or unknown exclusivity")
    if run.get("duplicate"):
        errors.append("duplicate reservation")
    if not run.get("exit_verified") or not run.get("released"):
        errors.append("cleanup incomplete")
    try:
        start, end = instant(run["start"]), instant(run["end"])
        samples = run["samples"]
        times = [instant(s["utc"]) for s in samples]
        if (end < start or not times or times != sorted(times) or
            times[0] > start or times[-1] < end or
            any((b-a).total_seconds() > 3 for a, b in zip(times, times[1:]))):
            errors.append("incomplete observation interval")
        if any(s.get("reservation") != grant.get("id") or s.get("child") != child
               or s.get("degraded") is not False for s in samples):
            errors.append("stale or conflicting sample")
    except (KeyError, TypeError, ValueError):
        errors.append("missing observation interval")
    return errors
