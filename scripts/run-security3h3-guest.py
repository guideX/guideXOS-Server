#!/usr/bin/env python3
"""Exclusive QAC qualification using real PS/2 input through QMP."""
import importlib.util
import json
import re
import shutil
import subprocess
import sys
import time
import uuid
from datetime import datetime, timezone
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
BASE = ROOT / "out/validation/security3h3"
spec = importlib.util.spec_from_file_location("supervisor", ROOT / "scripts/run-security3h2-guest.py")
q = importlib.util.module_from_spec(spec)
spec.loader.exec_module(q)
q.BASE = BASE

def main():
    candidate = BASE / "candidate-v3"
    manifest = json.loads((BASE / "candidate-v3-manifest.json").read_text())
    if q.tree(candidate / "ESP") != (manifest["espTreeSha256"], manifest["espFileCount"]):
        raise RuntimeError("Candidate ESP hash mismatch")
    for key, path in (("varsSha256", candidate / "vars.fd"), ("qemuSha256", q.QEMU),
                      ("codeSha256", q.CODE)):
        if q.sha(path) != manifest[key]: raise RuntimeError(key + " mismatch")
    run = BASE / "runs" / (datetime.now(timezone.utc).strftime("%Y%m%dT%H%M%SZ") + "-" + uuid.uuid4().hex[:8])
    run.mkdir(parents=True)
    def save(name, value):
        (run / name).write_text(json.dumps(value, indent=2, default=str) + "\n")
    first = q.snapshot(); save("qac-preflight.json", first)
    if not first["eligible"]:
        save("result.json", {"status": "QAC_DEFERRED", "admitted": False}); return 20
    shutil.copytree(candidate / "ESP", run / "ESP")
    shutil.copyfile(candidate / "vars.fd", run / "vars.fd")
    q.PORT = q.select_qmp_port()
    serial = run / "serial.log"
    args = ["-name", "SECURITY3H3-Diagnostic", "-machine", "pc,accel=tcg", "-smp", "1",
        "-m", "1024M", "-cpu", "max",
        "-drive", f"if=pflash,format=raw,unit=0,file={q.CODE},readonly=on",
        "-drive", f"if=pflash,format=raw,unit=1,file={run / 'vars.fd'}",
        "-drive", f"format=raw,file=fat:rw:{run / 'ESP'}", "-boot", "menu=off",
        "-object", "rng-builtin,id=rng0",
        "-device", "virtio-rng-pci,rng=rng0,disable-modern=on,max-bytes=1024,period=1000",
        "-display", "none", "-monitor", "none", "-net", "none",
        "-serial", f"file:{serial}", "-qmp", f"tcp:127.0.0.1:{q.PORT},server=on,wait=off",
        "-no-reboot", "-d", "guest_errors", "-D", str(run / "qemu-debug.log")]
    final = q.snapshot(); save("qac-final-preflight.json", final)
    if not final["eligible"]:
        save("result.json", {"status": "QAC_DEFERRED", "admitted": False}); return 20
    save("launch.json", {"arguments": args, "candidate": manifest})
    row = None; monitor = None; error = None; quit_sent = False
    with (run / "qac-run.log").open("w") as log:
        child = subprocess.Popen([str(q.QAC), "run", "--project", "guideXOServer", "--mode", "acceptance",
                                 "--", str(q.QEMU), *args], stdout=log, stderr=subprocess.STDOUT)
        try:
            deadline = time.monotonic() + 300
            def content():
                return serial.read_text(errors="replace") if serial.exists() else ""
            def wait_for(pattern, timeout=45, after=0):
                end = min(deadline, time.monotonic() + timeout)
                while time.monotonic() < end and child.poll() is None:
                    text = content()
                    if "[SECURITY3H3] diagnostic admission prerequisites unavailable" in text or \
                            "[SECURITY3H3] fixture returned FAIL" in text:
                        raise RuntimeError("Diagnostic fixture prerequisites or launch failed; see serial.log")
                    match = re.search(pattern, text[after:])
                    if match: return match, after + match.end()
                    time.sleep(.15)
                raise RuntimeError("Guest evidence timeout: " + pattern)
            while time.monotonic() < deadline and child.poll() is None:
                listing = q.qac(["list"])
                row = q.owned_row(listing["stdout"], child.pid)
                if row and row["state"].lower() == "running" and row["childPid"] and \
                        q.netstat_listeners(q.PORT) == [row["childPid"]]:
                    verify = lambda: q.verify_owner(row["id"], child.pid, row["childPid"])
                    monitor = q.QMP(q.PORT, run / "qmp-transcript.jsonl", verify)
                    save("qac-owned.json", verify()); break
                time.sleep(.5)
            if not monitor: raise RuntimeError("Exclusive QMP ownership unavailable")
            wait_for(r"\[SECURITY3H3\] authenticated diagnostic session and PS2 pointer ready", 90)
            point_pattern = r"\[SECURITY3H3\] point ([\w-]+) x=0x([0-9A-Fa-f]+) y=0x([0-9A-Fa-f]+)"
            pointer_pattern = r"\[SECURITY3H3\] desktop pointer x=0x([0-9A-Fa-f]+) y=0x([0-9A-Fa-f]+) buttons=0x([0-9A-Fa-f]+)"
            def point(name):
                m, _ = wait_for(point_pattern.replace("([\\w-]+)", "(" + name + ")"))
                return int(m[2],16), int(m[3],16)
            def pointer():
                matches = list(re.finditer(pointer_pattern, content()))
                if matches: return int(matches[-1][1],16), int(matches[-1][2],16)
                return point("initial-pointer")
            def send(events):
                monitor.command("input-send-event", {"events": events})
            def move(target):
                for _ in range(100):
                    x,y = pointer(); dx,dy = target[0]-x, target[1]-y
                    if abs(dx) <= 2 and abs(dy) <= 2: return
                    events = []
                    for axis, delta in (("x",dx),("y",dy)):
                        if delta: events.append({"type":"rel","data":{"axis":axis,"value":max(-48,min(48,delta))}})
                    offset = len(content()); send(events)
                    wait_for(pointer_pattern, 5, offset)
                raise RuntimeError("Pointer failed to reach target")
            def click(target):
                move(target)
                offset = len(content())
                send([{"type":"btn","data":{"button":"left","down":True}}])
                wait_for(r"\[SECURITY3H3\] desktop pointer x=0x[0-9A-Fa-f]+ y=0x[0-9A-Fa-f]+ buttons=0x0*1\b", 5, offset)
                send([{"type":"btn","data":{"button":"left","down":False}}])
                time.sleep(.25)
            def screenshot(name):
                monitor.command("screendump", {"filename":str(run / name), "format":"png"})
            click(point("start"))
            click(point("control-panel"))
            click(point("recovery-icon"))
            request = point("request")
            responsive = r"\[SECURITY3H3\] displayed target=0x[0-9A-Fa-f]+ health=0x00000002"
            if re.search(responsive, content()): screenshot("responding.png")
            # PersistentStall=4, Available=0. The UI logs actual displayed state.
            displayed = r"\[SECURITY3H3\] displayed target=0x[0-9A-Fa-f]+ health=0x00000004 policy=0x00000000"
            wait_for(displayed, 40); screenshot("not-responding.png")
            click(request)
            _, declined_at = wait_for(r"\[SECURITY3H3\] application acknowledgement=declined", 30)
            screenshot("declined.png")
            # Wait for a fresh display of availability after the cooldown.
            wait_for(displayed, 30, declined_at)
            click(request)
            wait_for(r"\[SECURITY3H3\] application acknowledgement=accepted", 30)
            screenshot("recovery-requested.png")
            screenshot("waiting-for-progress.png")
            wait_for(r"\[SECURITY3H3\] recovery confirmed", 30)
            screenshot("recovered.png")
            wait_for(r"\[SECURITY3H3\] fixture returned PASS", 30)
            monitor.command("quit"); quit_sent = True
            child.wait(timeout=30)
        except Exception as exc:
            error = str(exc)
            if not monitor and row and child.poll() is None:
                try:
                    verify = lambda: q.verify_owner(row["id"], child.pid, row["childPid"])
                    verify()
                    monitor = q.QMP(q.PORT, run / "qmp-transcript.jsonl", verify)
                    save("qac-owned.json", verify())
                except Exception as cleanup: error += "; reconnect: " + str(cleanup)
            if monitor and child.poll() is None:
                try:
                    monitor.command("quit"); quit_sent = True; child.wait(timeout=30)
                except Exception as cleanup: error += "; cleanup: " + str(cleanup)
        finally:
            if monitor: monitor.close()
    after = q.snapshot(); save("qac-final.json", after)
    release = q.qac(["inspect", row["id"]]) if row else None
    try: released = json.loads(release["stdout"])
    except (TypeError, ValueError): released = {}
    text = serial.read_text(errors="replace") if serial.exists() else ""
    actions = re.findall(r"\[SECURITY3H3\] desktop request input target=0x([0-9A-Fa-f]+) generation=0x([0-9A-Fa-f]+) result=0x([0-9A-Fa-f]+)", text)
    targets = re.findall(r"\[SECURITY3H3\] application acknowledgement=(?:declined|accepted) target=0x([0-9A-Fa-f]+)", text)
    matching = len(actions) >= 2 and len(targets) >= 2 and all(int(a[2],16)==0 for a in actions) and \
        len({int(a[0],16) for a in actions} | {int(t,16) for t in targets}) == 1
    observations = {
        "desktopOpened": "[SECURITY3H3] desktop opened Application Recovery" in text,
        "inputAndMatchingRequests": matching,
        "declined": "[SECURITY3H3] application acknowledgement=declined" in text,
        "confirmed": "[SECURITY3H3] recovery confirmed" in text,
        "returned": "[SECURITY3H3] fixture returned PASS" in text,
        "cleanup": "resourcesReleased=yes schedulerStackReaped=yes" in text,
        "schedulerSelfTest": "[NATIVE-SCHEDULER-SELFTEST] result=PASS" in text,
        "released": bool(row and released.get("state") == "Released" and released.get("processId") == row["childPid"] and after["eligible"])
    }
    passed = all(observations.values()) and quit_sent and child.returncode == 0 and not error
    save("result.json", {"status":"PASS" if passed else "PARTIAL", "observations":observations,
         "reservation":row, "release":release, "qacExit":child.returncode, "quitSent":quit_sent,
         "error":error, "serialSha256":q.sha(serial) if serial.exists() else None})
    print(run, json.dumps(observations), error or "")
    return 0 if passed else 1

if __name__ == "__main__":
    sys.exit(main())
