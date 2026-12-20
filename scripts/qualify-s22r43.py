"""Run one fresh QAC-managed S22R43 guest. Requires Windows and Pillow."""
import argparse
import hashlib
import json
from pathlib import Path
import re
import shutil
import socket
import subprocess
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
    name = "guideXOS-S22R43-"+uuid.uuid4().hex[:8]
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
    result = {"profile": a.profile, "isoSha256": a.sha256.lower(), "command": command,
              "gates": {}, "screenshots": {}, "outcome": "INCOMPLETE"}
    proc = qmp = None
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
                    qmp = Qmp(sock, log)
                    qmp.call("qmp_capabilities")
                    require(qmp.call("query-name").get("name") == name, "QMP name mismatch")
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
                    and inspect.get("processIdentity"),
                    "QAC has not recorded child identity")
            require(re.search(r"QEMU PID "+str(inspect["processId"])+r" \|", listing),
                    "Recorded child is absent from QAC process census")
            require(len(qmp.call("query-cpus-fast"))==1, "Unexpected CPU count")
            qmp.call("cont")
            wait_for(lambda t: "[KERNEL] Entering main loop" in t and "[desktop]" in t, 180, "desktop")
            qmp.hmp("sendkey f11")
            wait_for(lambda t: "[S22R42] surface-upload=complete" in t, 120, "first render")
            screenshot("first")
            result["gates"]["launchAndUpload"] = True
            qmp.hmp("sendkey shift-equal")
            wait_for(lambda t: "[S22R42] input-event=keyboard" in t, 40, "keyboard")
            time.sleep(2)
            screenshot("increment")
            try:
                width, height = result["screenshots"]["first"]["size"]
                for _ in range(4):
                    qmp.hmp("mouse_move -2000 -2000")
                    time.sleep(0.25)
                qmp.hmp(f"mouse_move {(width-240)//2+200} {(height-120)//2+24+75}")
                time.sleep(1)
                qmp.hmp("mouse_button 1")
                time.sleep(0.3)
                qmp.hmp("mouse_button 0")
                wait_for(lambda t: "[S22R42] input-event=mouse" in t, 12, "mouse")
                screenshot("mouse")
                result["gates"]["mouseDelivery"] = True
            except Exception as exc:
                result["mouseEvidenceGap"] = str(exc)
            qmp.hmp("sendkey f11")
            wait_for(lambda t: "[S22R42] cross-owner-denied=PASS" in t, 90, "second instance")
            screenshot("second")
            result["gates"]["twoInstances"] = True
            qmp.hmp("sendkey q")
            wait_for(lambda t: "[S22R42] window-close=PASS" in t and
                     "[S22R42] cleanup=complete" in t, 60, "normal close")
            qmp.hmp("sendkey f")
            wait_for(lambda t: t.count("[S22R42] cleanup=complete")>=2, 60, "fault cleanup")
            screenshot("after-fault")
            result["gates"]["closeAndCleanup"] = True
            qmp.hmp("sendkey f11")
            wait_for(lambda t: t.count("[S22R42] window-created=PASS")>=3, 90, "relaunch")
            result["gates"]["relaunch"] = True
            result["outcome"] = "AUTOMATED_INTERACTION_PARTIAL"
        except Exception as exc:
            result["failure"] = str(exc)
        finally:
            if qmp:
                try:
                    qmp.call("quit")
                    result["ownedQmpQuit"] = True
                except Exception as exc:
                    result["quitError"] = str(exc)
                qmp.close()
            elif proc and proc.poll() is None:
                # Interrupt only this invocation's QAC client.
                import signal
                proc.send_signal(signal.CTRL_BREAK_EVENT)
            if proc:
                try:
                    proc.wait(timeout=30)
                except subprocess.TimeoutExpired:
                    result["clientStillRunning"] = True
                result["qacExitCode"] = proc.poll()
            result["sourceDataUnchanged"] = sha(a.data) == original_data
            (a.output/"summary.json").write_text(json.dumps(result, indent=2)+"\n")
    print(json.dumps(result, indent=2))
    return 0 if result["outcome"] == "AUTOMATED_INTERACTION_PARTIAL" else 1

if __name__ == "__main__":
    raise SystemExit(main())
