"""Owned FONT16R2 guest observer. Commands are entered at the console.

Only 'finish' after guest shutdown evidence permits acceptance cleanup.
An explicit 'abort REASON' records a failed attempt before owned cleanup.
"""
import hashlib
import json
import socket
import struct
import subprocess
import sys
import time
import uuid
import zlib
from pathlib import Path

from . import font15r4r6r2_acceptance as runner
from font15r1_qmp import WindowsEndpointVerifier


def save_png(ppm, png):
    image = runner.pointer_settling.PpmImage.read(ppm)
    def chunk(kind, data):
        return struct.pack(">I", len(data)) + kind + data + struct.pack(">I", zlib.crc32(kind + data))
    rows = b"".join(b"\0" + image.pixels[y*image.width*3:(y+1)*image.width*3]
                    for y in range(image.height))
    png.write_bytes(b"\x89PNG\r\n\x1a\n" +
                    chunk(b"IHDR", struct.pack(">IIBBBBB", image.width, image.height, 8, 2, 0, 0, 0)) +
                    chunk(b"IDAT", zlib.compress(rows)) + chunk(b"IEND", b""))


def accepted_markers(serial, trace):
    names = ["requested", "quiesced", "filesystem-start", "filesystem-complete",
             "device-start", "device-complete", "accepted", "power-off"]
    lines = [line for line in serial.splitlines() if "[SHUTDOWN-BARRIER]" in line]
    if any("failed" in line or "stopped" in line for line in lines):
        return False
    index = 0
    for line in lines:
        if index < len(names) and ("[SHUTDOWN-BARRIER] " + names[index]) in line:
            index += 1
    events = [json.loads(line) for line in trace.splitlines() if line.strip()]
    responses = [x.get("response", {}) for x in events if x.get("kind") == "qmp-event"]
    guest = any(x.get("event") == "SHUTDOWN" and x.get("data", {}).get("guest") is True
                and x.get("data", {}).get("reason") == "guest-shutdown" for x in responses)
    stop = any(x.get("event") == "STOP" for x in responses)
    before_request = serial.split("[SHUTDOWN-BARRIER] requested", 1)[0]
    write = any("[VFS_WRITE_FILE] path=/fontsel" in line and "vfsStatus=VFS_OK" in line
                for line in before_request.splitlines())
    return index == len(names) and guest and stop and write


def main(plan_file):
    plan = json.loads(Path(plan_file).read_text(encoding="utf-8-sig"))
    root = Path(plan["evidenceDirectory"])
    trace = root / "qmp.jsonl"
    serial_path = root / "serial.log"
    if trace.exists() or serial_path.exists():
        raise RuntimeError("guest evidence already exists")
    cli = Path(plan["qacCli"])
    state = subprocess.check_output([str(cli), "list"], text=True)
    (root / "qac-preflight.txt").write_text(state, encoding="utf-8")
    if "Reservations: 0" not in state:
        raise RuntimeError("QAC occupied or census unavailable")
    for path, expected in plan["hashes"].items():
        h = hashlib.sha256()
        with Path(path).open("rb") as f:
            for data in iter(lambda: f.read(1024*1024), b""):
                h.update(data)
        if h.hexdigest() != expected:
            raise RuntimeError("identity mismatch: " + path)
    for port in (plan["qmpPort"], plan["displayPort"]):
        with socket.socket() as s:
            s.bind(("127.0.0.1", port))
    shots = root / "shots"
    shots.mkdir(exist_ok=False)
    sink = runner.JsonlEventSink(root / "runner.jsonl")
    admission = runner.start_qac_managed_run(
        qac_cli=cli, project="guideXOSServer", qemu_executable=Path(plan["qemuExecutable"]),
        qemu_arguments=plan["qemuArguments"], qmp_port=plan["qmpPort"],
        display_port=plan["displayPort"], evidence_directory=root, admission_seconds=30,
        event_sink=sink)
    session = runner.FontsGuestAcceptanceSession(
        admission, qmp_port=plan["qmpPort"], display_port=plan["displayPort"],
        qmp_trace=trace, screenshot_directory=shots,
        cursor_template=runner.pointer_settling.CursorTemplate.from_cpp_source(
            Path("kernel/core/desktop.cpp")),
        expected_qemu_executable=Path(plan["qemuExecutable"]), event_sink=sink)
    result = session.start()
    print(json.dumps(result.as_dict()), flush=True)
    if not result.guest_input_authorized:
        raise RuntimeError("QAC admission not authorized; inspect runner evidence")
    child = result.decision["child_pid"]
    verifier = WindowsEndpointVerifier()
    verifier.verify_listener(plan["displayPort"], child, 5)
    print("Commands: shot, click X Y, key QCODE, status, finish, abort REASON", flush=True)
    while True:
        line = input("guest> ").strip().split()
        if not line:
            continue
        try:
            session.qmp.verify_ownership()
            snap = admission.coordinator.inspect(result.request_id, timeout=3)
            if (snap.state != "Running" or not snap.owner_verified or snap.degraded or
                    snap.owner_pid != result.owner_pid or snap.child_pid != child):
                raise RuntimeError("QAC ownership changed")
            verifier.verify_listener(plan["displayPort"], child, 3)
            if line[0] == "shot":
                base = shots / uuid.uuid4().hex
                ppm, png = base.with_suffix(".ppm"), base.with_suffix(".png")
                session.qmp.screenshot(ppm)
                save_png(ppm, png)
                print(png, flush=True)
            elif line[0] == "click" and len(line) == 3:
                x, y = map(int, line[1:])
                result_click = session.click_control(target_position=(x, y),
                    target_region=(x-3, y-3, x+3, y+3), deadline=time.monotonic()+25)
                print(json.dumps(result_click.as_dict()), flush=True)
            elif line[0] == "key" and len(line) == 2:
                session.qmp.key(line[1])
            elif line[0] == "status":
                print(session.qmp._command("query-status"), flush=True)
                print(serial_path.read_text(encoding="utf-8", errors="replace")[-4000:]
                      if serial_path.exists() else "no serial", flush=True)
            elif line[0] in {"finish", "abort"}:
                status = session.qmp._command("query-status")["return"]
                serial = serial_path.read_text(encoding="utf-8", errors="replace")
                trace_data = trace.read_text(encoding="utf-8")
                if line[0] == "finish" and (
                    status.get("status") != "shutdown" or not accepted_markers(serial, trace_data)
                ):
                    raise RuntimeError("guest shutdown or write evidence incomplete")
                if line[0] == "abort" and len(line) < 2:
                    raise RuntimeError("abort requires a failure reason")
                (root / "cleanup-decision.json").write_text(json.dumps(
                    {"mode": line[0], "reason": " ".join(line[1:]), "status": status}, indent=2))
                cleanup = session.shutdown()
                (root / "cleanup.json").write_text(json.dumps(cleanup, indent=2))
                print(json.dumps(cleanup), flush=True)
                return
            else:
                print("Unknown command", flush=True)
        except Exception as exc:
            print(type(exc).__name__, str(exc), flush=True)


if __name__ == "__main__":
    main(sys.argv[1])
