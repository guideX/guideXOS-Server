"""Run one fresh RECOVERY9R3 diagnostic guest through QAC acceptance."""
import argparse
import ctypes
from ctypes import wintypes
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
    # QAC queues acceptance behind existing managed sessions. The CLI starts
    # the child only after the exclusive grant and prepare-launch succeed.
    return (p.returncode == 0 and
            re.search(r"QEMU processes: 0 \(0 foreign\)", p.stdout) is not None and
            re.search(r"Managed sessions: 0; queued: 0; blocked: 0", p.stdout) is not None and
            "Recovery: Required" not in p.stdout), p.stdout + p.stderr


def owns_listener(port, pid, parent, qemu):
    # Verify the direct child and listener without depending on PowerShell startup.
    kernel = ctypes.WinDLL("kernel32", use_last_error=True)
    class ProcessEntry(ctypes.Structure):
        _fields_ = [("size", wintypes.DWORD), ("usage", wintypes.DWORD),
                    ("pid", wintypes.DWORD), ("heap", ctypes.c_size_t),
                    ("module", wintypes.DWORD), ("threads", wintypes.DWORD),
                    ("parent", wintypes.DWORD), ("priority", wintypes.LONG),
                    ("flags", wintypes.DWORD), ("exe", wintypes.WCHAR * 260)]
    kernel.CreateToolhelp32Snapshot.restype = wintypes.HANDLE
    kernel.OpenProcess.restype = wintypes.HANDLE
    kernel.Process32FirstW.argtypes = [wintypes.HANDLE, ctypes.POINTER(ProcessEntry)]
    kernel.Process32NextW.argtypes = [wintypes.HANDLE, ctypes.POINTER(ProcessEntry)]
    kernel.CloseHandle.argtypes = [wintypes.HANDLE]
    kernel.QueryFullProcessImageNameW.argtypes = [
        wintypes.HANDLE, wintypes.DWORD, wintypes.LPWSTR, ctypes.POINTER(wintypes.DWORD)]
    snapshot = kernel.CreateToolhelp32Snapshot(2, 0)
    if snapshot == ctypes.c_void_p(-1).value:
        return False
    entry = ProcessEntry()
    entry.size = ctypes.sizeof(entry)
    found = False
    try:
        more = kernel.Process32FirstW(snapshot, ctypes.byref(entry))
        while more:
            if entry.pid == pid:
                found = entry.parent == parent
                break
            more = kernel.Process32NextW(snapshot, ctypes.byref(entry))
    finally:
        kernel.CloseHandle(snapshot)
    if not found:
        return False
    handle = kernel.OpenProcess(0x1000, False, pid)
    if not handle:
        return False
    try:
        buf = ctypes.create_unicode_buffer(32768)
        size = wintypes.DWORD(len(buf))
        if not kernel.QueryFullProcessImageNameW(handle, 0, buf, ctypes.byref(size)):
            return False
        if Path(buf.value).resolve() != qemu.resolve():
            return False
    finally:
        kernel.CloseHandle(handle)
    census = subprocess.run(["netstat", "-ano"], capture_output=True, text=True, timeout=15)
    return census.returncode == 0 and any(
        parts == ["TCP", f"127.0.0.1:{port}", "0.0.0.0:0", "LISTENING", str(pid)]
        for line in census.stdout.splitlines() if (parts := line.split()))


class Qmp:
    def __init__(self, port):
        self.socket = socket.create_connection(("127.0.0.1", port), timeout=20)
        self.stream = self.socket.makefile("rwb")
        try:
            self.read()
            self.command("qmp_capabilities")
        except (OSError, RuntimeError, ValueError):
            self.close()
            raise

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

def boot_ready(serial):
    output = read(serial)
    if "[KERNEL-FAULT] panic=" in output:
        raise RuntimeError("kernel halted before diagnostic command")
    return "Entering main loop (waiting for input)" in output


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--qac", type=Path, required=True)
    parser.add_argument("--qemu", type=Path, required=True)
    parser.add_argument("--media", type=Path, required=True)
    parser.add_argument("--output", type=Path, required=True)
    parser.add_argument("--scenario", choices=["pf", "df", "ud", "nested", "nmi", "mc", "compat"],
                        required=True)
    parser.add_argument("--execute", action="store_true", help="request an exclusive QAC run")
    parser.add_argument("--usb-boot", action="store_true",
                        help="boot private read-only ESP over USB for release-root compatibility")
    parser.add_argument("--data-image", type=Path, help="copy a dedicated FAT32 user-data image for compatibility")
    parser.add_argument("--trace", action="store_true",
                        help="capture QEMU exception and reset diagnostics for the owned guest")
    parser.add_argument("--screens", action="store_true",
                        help="capture owned guest screens to diagnose keyboard input")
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
    if args.data_image:
        if args.scenario != "compat" or not args.usb_boot:
            parser.error("data image requires the compatibility USB boot")
        shutil.copy2(args.data_image, out / "userdata.img")
    serial, log = out / "serial.log", out / "qac.log"
    with socket.socket() as sock:
        sock.bind(("127.0.0.1", 0))
        port = sock.getsockname()[1]
    command = [str(qac), "run", "--project", "guideXOSServer", "--mode", "acceptance",
               "--", str(qemu), "-machine", "pc,accel=tcg", "-smp", "1", "-m", "2048M",
               "-display", "none", "-vga", "std", "-net", "none",
               "-drive", f"if=pflash,format=raw,readonly=on,file={out / 'firmware.fd'}",
               * (["-drive", f"if=none,id=boot,format=raw,readonly=on,file=fat:ro:{out / 'esp'}",
                   "-device", "qemu-xhci", "-device", "usb-storage,drive=boot,bootindex=1"]
                  if args.usb_boot else
                  ["-drive", f"if=ide,format=raw,file=fat:rw:{out / 'esp'},index=0"]),
               *(["-drive", f"if=none,id=userdata,file={out / 'userdata.img'},format=raw",
                  "-device", "ide-hd,drive=userdata,serial=GXOS-DATA-V1"] if args.data_image else []),
               "-serial", f"file:{serial}", "-monitor", "none", "-no-reboot", "-no-shutdown",
               "-qmp", f"tcp:127.0.0.1:{port},server=on,wait=off"]
    if args.trace:
        command += ["-d", "int,cpu_reset,guest_errors", "-D", str(out / "qemu-int.log")]
    record = {"scenario": args.scenario, "command": command, "status": "INCOMPLETE",
              "preflight_status": status,
              "source_esp_tree_sha256": manifest["esp_tree_sha256"],
              "kernel_sha256": digest(out / "esp/kernel.elf")}
    if args.data_image:
        record["data_image_initial_sha256"] = digest(out / "userdata.img")
    process = None
    qmp = None
    try:
        with log.open("wb") as stream:
            process = subprocess.Popen(command, stdout=stream, stderr=subprocess.STDOUT)
            def launched():
                output = read(log)
                queued = re.search(r"QAC queued for exclusive acceptance: id=([a-f0-9]+)", output)
                if queued and "QAC QEMU launched:" not in output:
                    qac_text(qac, "cancel", queued[1])
                    raise RuntimeError("QAC became busy; owned queued reservation cancelled")
                return re.search(r"QAC QEMU launched: reservation=([a-f0-9]+) pid=(\d+)", output)
            match = wait_for(launched, 60, process)
            reservation, pid = match[1], int(match[2])
            if f"QAC exclusive reservation granted: id={reservation}" not in read(log):
                raise RuntimeError("exclusive grant missing from QAC launch record")
            record.update(reservation=reservation, qemu_pid=pid, qac_pid=process.pid)
            wait_for(lambda: owns_listener(port, pid, process.pid, qemu), 30, process)
            qmp = Qmp(port)
            wait_for(lambda: boot_ready(serial), 180, process)
            if args.scenario == "compat":
                wait_for(lambda: "[CPL3-FAULT-GATE] trigger=CTRL+ALT+D state=ARMED" in read(serial), 20, process)
                for key, stage in zip(("d", "u", "g", "p"), range(4)):
                    qmp.keys("ctrl", "alt", key)
                    marker = f"diagnostic=complete stage=0x{stage:02X} result=PASS"
                    wait_for(lambda: marker in read(serial), 30, process)
                record["status"] = "SERIAL_OBSERVED"
            else:
                qmp.keys("grave_accent")
                # Allow the desktop and PS/2 input queue to settle after boot.
                time.sleep(4)
                if args.screens:
                    qmp.command("screendump", {"filename": str(out / "shell.ppm")})
                for char in "rexx-recovery9 " + args.scenario:
                    qmp.keys({"-": "minus", " ": "spc"}.get(char, char))
                    time.sleep(0.40)
                if args.screens:
                    qmp.command("screendump", {"filename": str(out / "command.ppm")})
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
                    wait_for(lambda: "[RECOVERY9-RESULT] scenario=" + args.scenario in read(serial), 45, process)
                    if args.scenario == "df":
                        wait_for(lambda: "[DOUBLE-FAULT] emergency IST active; kernel halted" in read(serial), 10, process)
                    if args.scenario == "pf":
                        wait_for(lambda: "[REXX-STACK-GUARD] fatal=1 policy=kernel-halt" in read(serial), 10, process)
                    verifier = Path(__file__).with_name("verify-rexx-recovery9.py")
                    result = subprocess.check_output(["python", "-B", str(verifier), "--serial",
                                                      str(serial), "--scenario", args.scenario], text=True).strip()
                    record["status"] = result
    except (OSError, RuntimeError, TimeoutError, subprocess.SubprocessError) as exc:
        record["error"] = str(exc)
    finally:
        if not qmp and process and process.poll() is None:
            # A failure after launch can precede the normal QMP connection.
            # Reacquire it only for the verified direct child and listener.
            match = re.search(r"QAC QEMU launched: reservation=([a-f0-9]+) pid=(\d+)", read(log))
            if match:
                reservation, pid = match[1], int(match[2])
                record.update(reservation=reservation, qemu_pid=pid, qac_pid=process.pid)
                try:
                    if owns_listener(port, pid, process.pid, qemu):
                        qmp = Qmp(port)
                except (OSError, RuntimeError, subprocess.SubprocessError) as exc:
                    record["cleanup_error"] = str(exc)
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
            check = subprocess.run(["tasklist", "/FI", f"PID eq {pid}", "/FO", "CSV", "/NH"],
                                   capture_output=True, text=True, timeout=15)
            record["qemu_pid_exited"] = check.returncode == 0 and f'"{pid}"' not in check.stdout
            if not record["reservation_released"] or not record["qemu_pid_exited"]:
                record["cleanup_error"] = "Reservation release or child exit not verified"
        if (out / "qemu-int.log").exists():
            record["qemu_trace_sha256"] = digest(out / "qemu-int.log")
        if serial.exists():
            record["serial_sha256"] = digest(serial)
        if args.data_image:
            record["data_image_final_sha256"] = digest(out / "userdata.img")
        record["qac_degraded"] = "QAC warning:" in read(log) or "is degraded" in read(log)
        if record["qac_degraded"]:
            record["status"] = "INCOMPLETE_QAC_DEGRADED"
        (out / "run.json").write_text(json.dumps(record, indent=2) + "\n")
    observed = record["status"] == "SERIAL_OBSERVED" or (
        args.scenario == "nmi" and record["status"] ==
        "SERIAL_OBSERVED_REQUIRES_QAC_AND_INJECTION_PROVENANCE" and
        record.get("injection") == "QMP inject-nmi")
    return 0 if (observed and record.get("reservation_released") and
                 record.get("qemu_pid_exited") and not record.get("cleanup_error") and
                 not record.get("qac_degraded")) else 1


if __name__ == "__main__":
    raise SystemExit(main())
