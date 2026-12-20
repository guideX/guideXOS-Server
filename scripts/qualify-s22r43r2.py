"""Run one fresh QAC-managed S22R43 guest. Requires Windows and Pillow."""
import argparse
from datetime import datetime
import hashlib
import json
from pathlib import Path
import re
import shutil
import socket
import subprocess
import sys
import time
import uuid

from PIL import Image

def sha(path):
    with path.open("rb") as f:
        return hashlib.file_digest(f, "sha256").hexdigest()

def require(ok, message):
    if not ok:
        raise RuntimeError(message)

class Qmp:
    def __init__(self, sock, log):
        self.sock, self.log = sock, log
        self.file = sock.makefile("rwb", buffering=0)
        self.read()

    def read(self):
        line = self.file.readline()
        require(line, "QMP disconnected")
        self.log.write("RX " + line.decode(errors="replace"))
        self.log.flush()
        return json.loads(line)

    def call(self, execute, arguments=None):
        msg = {"execute": execute}
        if arguments is not None:
            msg["arguments"] = arguments
        data = json.dumps(msg) + "\n"
        self.log.write("TX " + data)
        self.log.flush()
        self.file.write(data.encode())
        while True:
            response = self.read()
            if "error" in response:
                raise RuntimeError(str(response["error"]))
            if "return" in response:
                return response["return"]

    def hmp(self, command):
        return self.call("human-monitor-command", {"command-line": command})

    def close(self):
        self.file.close()
        self.sock.close()

def main():
    p = argparse.ArgumentParser()
    p.add_argument("--profile", choices=["fxsave", "xsave"], required=True)
    p.add_argument("--application", choices=["tally", "viewer", "legacy", "viewer-legacy"], default="tally")
    for name in ("iso", "qac", "qemu", "firmware", "data", "output"):
        p.add_argument("--"+name, type=Path, required=True)
    p.add_argument("--sha256", required=True)
    a = p.parse_args()
    require(sha(a.iso) == a.sha256.lower(), "ISO hash mismatch")
    a.output.mkdir(parents=True, exist_ok=False)
    data = a.output/"userdata.img"
    original_data = sha(a.data)
    shutil.copyfile(a.data, data)
    require(sha(data) == original_data, "Data copy mismatch")
    serial = a.output/"serial.log"
    name = "guideXOS-S22R43R2-"+uuid.uuid4().hex[:8]
    with socket.socket() as s:
        s.bind(("127.0.0.1", 0))
        port = s.getsockname()[1]
    cpu = "qemu64,-xsave,-avx" if a.profile == "fxsave" else "max"
    args = ["-machine", "pc,accel=tcg", "-cpu", cpu, "-smp", "1,maxcpus=1",
            "-m", "2048M", "-vga", "std", "-display", "none",
            "-drive", f"if=pflash,format=raw,readonly=on,file={a.firmware}",
            "-drive", f"if=none,id=releasecdrom,file={a.iso},media=cdrom,readonly=on,format=raw",
            "-device", "ide-cd,drive=releasecdrom,bootindex=1",
            "-drive", f"if=none,id=userdata,file={data},format=raw,cache=writeback",
            "-device", "ide-hd,drive=userdata,serial=GXOS-DATA-V1",
            "-boot", "order=d", "-net", "none", "-serial", f"file:{serial}",
            "-rtc", "base=utc,clock=host", "-no-reboot", "-no-shutdown",
            "-monitor", "none", "-qmp", f"tcp:127.0.0.1:{port},server=on,wait=off",
            "-name", name, "-S"]
    command = [str(a.qac), "run", "--project", "guideXOSServer", "--mode", "acceptance",
               "--", str(a.qemu)] + args
    result = {"profile": a.profile, "application": a.application, "isoSha256": a.sha256.lower(), "command": command,
              "gates": {}, "screenshots": {}, "outcome": "INCOMPLETE"}
    proc = qmp = None
    owned = False
    def wait_for(predicate, seconds, label):
        end = time.monotonic()+seconds
        while time.monotonic()<end:
            text = serial.read_text(errors="replace") if serial.exists() else ""
            require("[KERNEL-FAULT]" not in text and "[KERNEL-EXCEPTION]" not in text,
                    "Kernel fault")
            if predicate(text):
                return text
            require(proc.poll() is None, "QAC exited during "+label)
            time.sleep(0.5)
        raise RuntimeError(label+" timed out")
    def screenshot(label):
        ppm = a.output/(label+".ppm")
        qmp.hmp(f'screendump "{ppm.as_posix()}"')
        with Image.open(ppm) as im:
            colors = dict((color, count) for count, color in im.convert("RGB").getcolors(1<<24))
            result["screenshots"][label] = {"size": list(im.size),
                "counterBackgroundPixels": colors.get((32,51,72), 0),
                "counterForegroundPixels": colors.get((232,244,255), 0),
                "sha256": sha(ppm)}
    with (a.output/"qmp.log").open("w", encoding="utf-8") as log, \
         (a.output/"qac.stdout.log").open("wb") as stdout, \
         (a.output/"qac.stderr.log").open("wb") as stderr:
        try:
            status = subprocess.check_output([str(a.qac), "status"], text=True)
            result["initialQacStatus"] = status
            require("Online" in status and "Managed sessions: 0; queued: 0; blocked: 0" in status,
                    "QAC admission is not idle and healthy")
            proc = subprocess.Popen(command, stdout=stdout, stderr=stderr,
                                    creationflags=subprocess.CREATE_NEW_PROCESS_GROUP)
            end = time.monotonic()+60
            while time.monotonic()<end:
                require(proc.poll() is None, "QAC exited before admission")
                try:
                    sock = socket.create_connection(("127.0.0.1", port), timeout=2)
                    sock.settimeout(20)
                    candidate = Qmp(sock, log)
                    candidate.call("qmp_capabilities")
                    if candidate.call("query-name").get("name") != name:
                        candidate.close()
                        raise RuntimeError("QMP name mismatch")
                    qmp = candidate
                    break
                except OSError:
                    time.sleep(0.5)
            require(qmp is not None, "QAC did not start the guest")
            listing = subprocess.check_output([str(a.qac), "list"], text=True)
            result["admittedQacList"] = listing
            ids = re.findall(r"^\s*([0-9a-f]{32})\s*\|[^\n]*\(PID "+str(proc.pid)+r"\)",
                             listing, re.MULTILINE | re.IGNORECASE)
            require(len(ids)==1, "Cannot identify owned QAC reservation")
            inspect = json.loads(subprocess.check_output([str(a.qac), "inspect", ids[0]], text=True))
            result["reservationInspection"] = inspect
            require(inspect.get("state") == "Running" and inspect.get("processId")
                    and inspect.get("processIdentity") and inspect.get("ownerLiveness") == "Verified",
                    "QAC has not recorded child identity")
            require(Path(inspect["processIdentity"]).resolve() == a.qemu.resolve(),
                    "QAC recorded a different executable")
            require(re.search(r"QEMU PID "+str(inspect["processId"])+r" \|", listing),
                    "Recorded child is absent from QAC process census")
            identity_command = (
                f"$p=Get-Process -Id {int(inspect['processId'])} -ErrorAction Stop; "
                "@{path=$p.Path;start=$p.StartTime.ToUniversalTime().ToString('o')} | ConvertTo-Json"
            )
            live = json.loads(subprocess.check_output(
                ["powershell", "-NoProfile", "-Command", identity_command], text=True))
            result["liveChildIdentity"] = live
            require(Path(live["path"]).resolve() == a.qemu.resolve(), "Live executable mismatch")
            recorded_start = datetime.fromisoformat(inspect["processStartTimeUtc"].replace("Z", "+00:00"))
            live_start = datetime.fromisoformat(live["start"].replace("Z", "+00:00"))
            require(abs((recorded_start-live_start).total_seconds()) < 1,
                    "Live child start time mismatch")
            owned = True
            require(len(qmp.call("query-cpus-fast"))==1, "Unexpected CPU count")
            qmp.call("cont")
            wait_for(lambda t: "[KERNEL] Entering main loop" in t and "[desktop]" in t, 180, "desktop")
            sys.dont_write_bytecode = True
            from qualify_s22r43r2_scenarios import exercise
            exercise(qmp, wait_for, screenshot, a.output, result, a.application)
            result["outcome"] = ("SCENARIOS_PARTIAL" if result.get("legacyEvidenceGap")
                                 else "SCENARIOS_COMPLETED")
        except Exception as exc:
            result["failure"] = str(exc)
        finally:
            if qmp and owned:
                try:
                    qmp.call("quit")
                    result["ownedQmpQuit"] = True
                except Exception as exc:
                    result["quitError"] = str(exc)
                qmp.close()
            elif proc and proc.poll() is None:
                if qmp:
                    qmp.close()
                # Interrupt only this invocation's QAC client.
                import signal
                proc.send_signal(signal.CTRL_BREAK_EVENT)
            if proc:
                try:
                    proc.wait(timeout=120)
                except subprocess.TimeoutExpired:
                    result["clientStillRunning"] = True
                result["qacExitCode"] = proc.poll()
            result["sourceDataUnchanged"] = sha(a.data) == original_data
            for command_name in ("status", "list", "queue"):
                census = subprocess.run([str(a.qac), command_name], capture_output=True,
                                        text=True, timeout=20, check=False)
                result["finalQac" + command_name.title()] = census.stdout + census.stderr
            reservation = result.get("reservationInspection", {}).get("id")
            result["reservationReleased"] = bool(reservation and reservation not in result["finalQacList"])
            if result.get("qacExitCode") != 0 or not result.get("reservationReleased") or not result.get("sourceDataUnchanged"):
                result["outcome"] = "INCOMPLETE"
            (a.output/"summary.json").write_text(json.dumps(result, indent=2)+"\n")
    print(json.dumps(result, indent=2))
    return 0 if result["outcome"] == "SCENARIOS_COMPLETED" else 1

if __name__ == "__main__":
    raise SystemExit(main())
