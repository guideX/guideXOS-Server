"""Run one fresh diagnostic guest through QAC acceptance. Windows only."""
import argparse
import hashlib
import json
from pathlib import Path
import re
import shutil
import socket
import subprocess
import time


def digest(path):
    h = hashlib.sha256()
    with path.open("rb") as stream:
        for block in iter(lambda: stream.read(1024 * 1024), b""):
            h.update(block)
    return h.hexdigest()


def qac_text(qac, *args):
    return subprocess.run([str(qac), *args], capture_output=True, text=True, timeout=20)


def available(qac):
    p = qac_text(qac, "status")
    return (p.returncode == 0 and "QEMU processes: 0 (0 foreign)" in p.stdout and
            "Managed sessions: 0; queued: 0; blocked: 0" in p.stdout and
            "Recovery: Required" not in p.stdout), p.stdout + p.stderr


def owns_listener(port, pid, parent, qemu):
    # Verify the listener belongs to the exact QAC child before sending QMP.
    script = (
        f"$p=Get-CimInstance Win32_Process -Filter 'ProcessId = {pid}'; "
        f"$l=@(Get-NetTCPConnection -State Listen -LocalAddress 127.0.0.1 -LocalPort {port} "
        "-ErrorAction SilentlyContinue); "
        "$p | Select-Object ProcessId,ParentProcessId,ExecutablePath | ConvertTo-Json -Compress; "
        "$l | Select-Object OwningProcess | ConvertTo-Json -Compress")
    p = subprocess.run(["pwsh", "-NoProfile", "-Command", script], capture_output=True,
                       text=True, timeout=15)
    try:
        lines = p.stdout.strip().splitlines()
        proc, listener = json.loads(lines[0]), json.loads(lines[1])
        return (p.returncode == 0 and proc["ProcessId"] == pid and
                proc["ParentProcessId"] == parent and listener["OwningProcess"] == pid and
                Path(proc["ExecutablePath"]).resolve() == qemu.resolve())
    except (ValueError, KeyError, IndexError, TypeError):
        return False


class Qmp:
    def __init__(self, port):
        self.socket = socket.create_connection(("127.0.0.1", port), timeout=5)
        self.stream = self.socket.makefile("rwb")
        self.read()
        self.command("qmp_capabilities")

    def read(self):
        line = self.stream.readline()
        if not line:
            raise RuntimeError("QMP disconnected")
        return json.loads(line)

    def command(self, name, arguments=None):
        request = {"execute": name}
        if arguments is not None:
            request["arguments"] = arguments
        self.stream.write((json.dumps(request) + "\r\n").encode())
        self.stream.flush()
        while True:
            response = self.read()
            if "error" in response:
                raise RuntimeError(str(response["error"]))
            if "return" in response:
                return response["return"]

    def keys(self, *keys):
        self.command("send-key", {"keys": [{"type": "qcode", "data": k} for k in keys],
                                  "hold-time": 100})

    def close(self):
        self.stream.close()
        self.socket.close()


def wait_for(predicate, seconds, process):
    end = time.monotonic() + seconds
    while time.monotonic() < end:
        value = predicate()
        if value:
            return value
        if process.poll() is not None:
            raise RuntimeError("QAC exited before the expected evidence")
        time.sleep(0.25)
    raise TimeoutError("bounded observation window expired")


def read(path):
    return path.read_text(errors="replace") if path.exists() else ""


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--qac", type=Path, required=True)
    parser.add_argument("--qemu", type=Path, required=True)
    parser.add_argument("--media", type=Path, required=True)
    parser.add_argument("--output", type=Path, required=True)
    parser.add_argument("--scenario", choices=["pf", "df", "ud", "nested", "nmi", "mc", "compat"],
                        required=True)
    parser.add_argument("--execute", action="store_true", help="request an exclusive QAC run")
    args = parser.parse_args()
    qac, qemu, media, out = (p.resolve() for p in (args.qac, args.qemu, args.media, args.output))
    ready, status = available(qac)
    print(status)
    if not ready:
        print("NOT_RUN: QAC admission is unavailable; existing reservations were preserved.")
        return 2
    if args.scenario == "mc":
        print("NOT_RUN: no qualified machine-check injection mechanism is configured.")
        return 2
    if not args.execute:
        print("Preflight only. Use --execute to request an exclusive acceptance run.")
        return 0
    if out.exists() or media == out or media in out.parents:
        parser.error("output must be new and outside the source media")
    manifest = json.loads((media / "media-manifest.json").read_text())
    for name, expected in manifest["files_sha256"].items():
        if digest(media / name) != expected:
            raise RuntimeError("source media hash mismatch: " + name)
    out.mkdir(parents=True)
    shutil.copytree(media / "esp", out / "esp")
    shutil.copy2(media / "firmware.fd", out / "firmware.fd")
    serial, log = out / "serial.log", out / "qac.log"
    with socket.socket() as sock:
        sock.bind(("127.0.0.1", 0))
        port = sock.getsockname()[1]
    command = [str(qac), "run", "--project", "guideXOSServer", "--mode", "acceptance",
               "--", str(qemu), "-machine", "pc,accel=tcg", "-smp", "1", "-m", "2048M",
               "-display", "none", "-vga", "std", "-net", "none",
               "-drive", f"if=pflash,format=raw,readonly=on,file={out / 'firmware.fd'}",
               "-drive", f"if=ide,format=raw,file=fat:rw:{out / 'esp'},index=0",
               "-serial", f"file:{serial}", "-monitor", "none", "-no-reboot", "-no-shutdown",
               "-qmp", f"tcp:127.0.0.1:{port},server=on,wait=off"]
    record = {"scenario": args.scenario, "command": command, "status": "INCOMPLETE",
              "source_esp_tree_sha256": manifest["esp_tree_sha256"],
              "kernel_sha256": digest(out / "esp/kernel.elf")}
    process = None
    qmp = None
    try:
        with log.open("wb") as stream:
            process = subprocess.Popen(command, stdout=stream, stderr=subprocess.STDOUT)
            match = wait_for(lambda: re.search(r"QAC QEMU launched: reservation=([a-f0-9]+) pid=(\d+)",
                                              read(log)), 60, process)
            reservation, pid = match[1], int(match[2])
            record.update(reservation=reservation, qemu_pid=pid, qac_pid=process.pid)
            wait_for(lambda: owns_listener(port, pid, process.pid, qemu), 30, process)
            qmp = Qmp(port)
            wait_for(lambda: "Entering main loop (waiting for input)" in read(serial), 180, process)
            if args.scenario == "compat":
                wait_for(lambda: "[CPL3-FAULT-GATE] trigger=CTRL+ALT+D state=ARMED" in read(serial), 20, process)
                for key, stage in zip(("d", "u", "g", "p"), range(4)):
                    qmp.keys("ctrl", "alt", key)
                    marker = f"diagnostic=complete stage=0x{stage:02X} result=PASS"
                    wait_for(lambda: marker in read(serial), 30, process)
                record["status"] = "SERIAL_OBSERVED"
            else:
                qmp.keys("grave_accent")
                time.sleep(2)
                for char in "rexx-recovery9 " + args.scenario:
                    qmp.keys({"-": "minus", " ": "spc"}.get(char, char))
                    time.sleep(0.16)
                qmp.keys("ret")
                if args.scenario == "nmi":
                    wait_for(lambda: "[RECOVERY9-ARMED] scenario=0x00000005" in read(serial), 15, process)
                    supported = {item["name"] for item in qmp.command("query-commands")}
                    if "inject-nmi" not in supported:
                        record["status"] = "NOT_RUN_UNSUPPORTED_NMI"
                    else:
                        qmp.command("inject-nmi")
                        record["injection"] = "QMP inject-nmi"
                if record["status"] == "INCOMPLETE":
                    wait_for(lambda: "[RECOVERY9-RESULT] scenario=" + args.scenario in read(serial), 30, process)
                    verifier = Path(__file__).with_name("verify-rexx-recovery9.py")
                    result = subprocess.check_output(["python", "-B", str(verifier), "--serial",
                                                      str(serial), "--scenario", args.scenario], text=True).strip()
                    record["status"] = result
    except (OSError, RuntimeError, TimeoutError, subprocess.SubprocessError) as exc:
        record["error"] = str(exc)
    finally:
        if qmp:
            try:
                # Recheck ownership before cleanup. Never send commands to a foreign listener.
                if owns_listener(port, record["qemu_pid"], process.pid, qemu):
                    qmp.command("quit")
                    record["quit_requested"] = True
            except (OSError, RuntimeError, subprocess.SubprocessError) as exc:
                record["cleanup_error"] = str(exc)
            finally:
                qmp.close()
        elif process and process.poll() is None:
            match = re.search(r"QAC reservation requested: id=([a-f0-9]+)", read(log))
            if match and "QAC QEMU launched:" not in read(log):
                cancel = qac_text(qac, "cancel", match[1])
                record["cancel_exit_code"] = cancel.returncode
        if process:
            try:
                record["qac_exit_code"] = process.wait(timeout=25)
            except subprocess.TimeoutExpired:
                record["cleanup_error"] = "QAC owner remains active; recovery required"
        record["post_status"] = qac_text(qac, "status").stdout
        listing = qac_text(qac, "list").stdout
        record["post_list"] = listing
        if record.get("reservation"):
            record["reservation_released"] = record["reservation"] not in listing
            pid = record["qemu_pid"]
            check = subprocess.run(["pwsh", "-NoProfile", "-Command",
                f"if (Get-Process -Id {pid} -ErrorAction SilentlyContinue) {{ exit 1 }}; exit 0"],
                capture_output=True, timeout=15)
            record["qemu_pid_exited"] = check.returncode == 0
            if not record["reservation_released"] or not record["qemu_pid_exited"]:
                record["cleanup_error"] = "Reservation release or child exit not verified"
        if serial.exists():
            record["serial_sha256"] = digest(serial)
        (out / "run.json").write_text(json.dumps(record, indent=2) + "\n")
    return 0 if record["status"] == "SERIAL_OBSERVED" and not record.get("cleanup_error") else 1


if __name__ == "__main__":
    raise SystemExit(main())
