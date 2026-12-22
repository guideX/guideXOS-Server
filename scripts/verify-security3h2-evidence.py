#!/usr/bin/env python3
"""Verify a released SECURITY3H-2 guest run using its saved evidence."""
import hashlib
import json
import sys
from pathlib import Path


def main():
    run = Path(sys.argv[1])
    load = lambda name: json.loads((run / name).read_text(encoding="utf-8"))
    result = load("qualification-result.json")
    launch = load("launch.json")
    owned = load("qac-owned.json")
    serial = (run / "serial.log").read_bytes()
    content = serial.decode("utf-8", errors="replace")
    markers = [
        "request pending negative", "application acknowledgement=declined",
        "decline observed; request pending positive", "application acknowledgement=accepted",
        "subsequent progress observed; monitor recovered", "terminal stage=0x00000003",
        "fixture launch result=PASS",
    ]
    positions = [content.find("[SECURITY3H2] " + marker) for marker in markers]
    assert min(positions) >= 0 and all(a < b for a, b in zip(positions, positions[1:]))
    for marker in ("[NATIVE-SCHEDULER-SELFTEST] result=PASS",
                   "service-progress-during-app-suspension", "schedulerState=Completed",
                   "stackReleased=yes", "state=Exited hasExitStatus=yes exitStatus=0x00000000",
                   "resourcesReleased=yes schedulerStackReaped=yes"):
        assert marker in content, marker
    desktop = content[positions[-1]:]
    assert "[KERNEL] Entering main loop" in desktop and "[desktop]" in desktop
    assert result["status"] == "PASS" and result["final"]["eligible"]
    assert hashlib.sha256(serial).hexdigest() == result["serialSha256"]
    release = result["reservationFinal"]
    assert release["state"] == "Released" and not release["degraded"]
    assert release["id"] == owned["reservation"]["id"]
    assert release["processId"] == owned["child"]["pid"]
    assert release["ownerLiveness"] == "Verified"
    log = (run / "qac-run.log").read_text(encoding="utf-8", errors="replace")
    assert "is degraded" not in log.lower() and "exitCode=0" in log
    assert "QAC reservation released: id=" + release["id"] in log
    transcript = [json.loads(line) for line in
                  (run / "qmp-transcript.jsonl").read_text(encoding="utf-8").splitlines()]
    commands = [entry["payload"].get("execute") for entry in transcript if entry["direction"] == "send"]
    assert commands == ["qmp_capabilities", "screendump", "quit"]
    assert (run / "desktop.png").stat().st_size > 0
    assert launch["sourceCommit"] == launch["candidate"]["sourceCommit"]
    print("PASS", launch["sourceCommit"], release["id"], result["serialSha256"])


if __name__ == "__main__":
    main()
