#!/usr/bin/env python3
"""Bounded QAC-owned S22R31 AMD64 guest run.

The runner requires an otherwise idle guideXOS QAC acceptance lane, boots only
the exact candidate and disposable data image recorded in manifest-preflight,
and refuses to proceed past any failed gate. It never launches unmanaged QEMU.
"""

import hashlib
import json
import pathlib
import queue
import re
import signal
import socket
import subprocess
import sys
import threading
import time
from datetime import datetime, timezone


def utc_now():
    return datetime.now(timezone.utc).isoformat()


def sha256(path):
    digest = hashlib.sha256()
    with open(path, "rb") as stream:
        for chunk in iter(lambda: stream.read(1024 * 1024), b""):
            digest.update(chunk)
    return digest.hexdigest()


def require(condition, message):
    if not condition:
        raise RuntimeError(message)


if len(sys.argv) != 2:
    raise SystemExit("usage: run-s22r31-qac-guest.py <run-directory>")

run = pathlib.Path(sys.argv[1]).resolve()
manifest_path = run / "manifest-preflight.json"
manifest = json.loads(manifest_path.read_text(encoding="utf-8"))
out = run / "output"
screens = out / "screenshots"
screens.mkdir(parents=True, exist_ok=True)

qac = manifest["qacCli"]
qemu = manifest["qemuExecutable"]
iso = manifest["iso"]
data = manifest["userDataDisposableCopy"]
firmware = manifest["qemuFirmware"]
source_data = manifest["userDataAcceptedSource"]
deadline_seconds = min(600, int(manifest.get("hostTimeoutSeconds", 600)))
started_utc = utc_now()
qmp_path = out / "qmp-transcript.jsonl"
serial_path = out / "serial.log"
qac_stdout_path = out / "qac-run.stdout.log"
qac_stderr_path = out / "qac-run.stderr.log"
summary_path = run / "execution-summary.json"

events = []
milestones = {}
failure = None
qac_process = None
qmp_socket = None
qmp_reader = None
qmp_writer = None
transcript = qmp_path.open("w", encoding="utf-8", newline="\n")
reservation_released = False
guest_shutdown = "not-requested"
qac_exit = None
qemu_name = "guideXOS-S22R31-CPL3-TERMINATION-DIAGNOSTIC"
qmp_port_sock = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
qmp_port_sock.bind(("127.0.0.1", 0))
qmp_port = qmp_port_sock.getsockname()[1]
qmp_port_sock.close()


def record(direction, value):
    transcript.write(json.dumps({"timestampUtc": utc_now(), "direction": direction,
                                 "line": value}, separators=(",", ":")) + "\n")
    transcript.flush()


def note(name, detail=None):
    event = {"atUtc": utc_now(), "event": name}
    if detail is not None:
        event["detail"] = detail
    events.append(event)


def qac_text(command):
    result = subprocess.run([qac, command], capture_output=True, text=True,
                            timeout=20, check=False)
    text = result.stdout + result.stderr
    require(result.returncode == 0, f"QAC {command} failed ({result.returncode}): {text}")
    return text


def qac_preflight():
    status = qac_text("status")
    sessions = qac_text("list")
    queue = qac_text("queue")
    (out / "qac-preflight-status.txt").write_text(status, encoding="utf-8")
    (out / "qac-preflight-list.txt").write_text(sessions, encoding="utf-8")
    (out / "qac-preflight-queue.txt").write_text(queue, encoding="utf-8")
    require("Coordinator: Online" in status, "QAC coordinator is not online")
    require("QEMU processes: 0 (0 foreign)" in status,
            "QAC reports an active or foreign QEMU process")
    require("Managed sessions: 0; queued: 0; blocked: 0" in status,
            "QAC has a managed session, queued request, or blocked request")
    require("Reservations: 0" in sessions, "QAC has a held reservation")
    require("Queued reservations: 0" in queue, "QAC queue is not empty")
    note("exclusive-qac-lane-verified", {"status": status.strip(),
                                           "sessions": sessions.strip(),
                                           "queue": queue.strip()})


def qmp_command(name, arguments=None, timeout=15):
    qmp_command.next_id += 1
    request_id = qmp_command.next_id
    request = {"execute": name, "id": request_id}
    if arguments is not None:
        request["arguments"] = arguments
    line = json.dumps(request, separators=(",", ":"))
    record("TX", line)
    qmp_writer.write((line + "\r\n").encode("utf-8"))
    qmp_writer.flush()
    until = time.monotonic() + timeout
    while time.monotonic() < until:
        raw = qmp_reader.readline()
        if not raw:
            raise RuntimeError(f"QMP disconnected waiting for {name}")
        decoded = raw.decode("utf-8", errors="replace").strip()
        record("RX", decoded)
        response = json.loads(decoded)
        if response.get("id") != request_id:
            continue
        if "error" in response:
            raise RuntimeError(f"QMP {name} error: {response['error']}")
        return response.get("return")
    raise TimeoutError(f"QMP response timeout for {name}")


qmp_command.next_id = 0


def connect_qmp(timeout=45):
    global qmp_socket, qmp_reader, qmp_writer
    until = time.monotonic() + timeout
    error = None
    while time.monotonic() < until:
        if qac_process.poll() is not None:
            raise RuntimeError(f"QAC run exited before QMP connected: {qac_process.returncode}")
        try:
            qmp_socket = socket.create_connection(("127.0.0.1", qmp_port), timeout=2)
            qmp_socket.settimeout(20)
            qmp_reader = qmp_socket.makefile("rb")
            qmp_writer = qmp_socket.makefile("wb")
            greeting = qmp_reader.readline()
            require(bool(greeting), "QMP closed before sending its greeting")
            record("RX", greeting.decode("utf-8", errors="replace").strip())
            return
        except OSError as exc:
            error = str(exc)
            time.sleep(0.2)
    raise TimeoutError(f"QMP did not become ready: {error}")


def serial_text():
    try:
        return serial_path.read_text(encoding="utf-8", errors="replace")
    except FileNotFoundError:
        return ""


def serial_for_marker_parse(text):
    # PIT heartbeat logging can interrupt a multi-call diagnostic serial line.
    # Remove only the independent heartbeat record, then rejoin the fragments
    # so the test validates the full marker without assuming atomic UART output.
    without_heartbeat = re.sub(r"\[KERNEL-HEARTBEAT\][^\r\n]*(?:\r?\n)?", "", text)
    return without_heartbeat


FAILURE_MARKERS = (
    "[S22R30-SCHED] failure=", "[S22R31-CANCEL] decision=REJECTED",
    "[S22R31-CANCEL] failure=", "[S22R31-REAP] decision=REJECTED",
    "[S22R31-REAP] failure=", "[S22R31] diagnostic-sequence=FAIL",
    "[S22R31] status=FAIL", "[CPL3] status=failed",
    "[CPL3-FAULT] status=failed", "context restoration failed",
)


def wait_for(label, predicate, timeout):
    until = min(time.monotonic() + timeout, run_deadline)
    while time.monotonic() < until:
        text = serial_text()
        for marker in FAILURE_MARKERS:
            if marker.casefold() in text.casefold():
                raise RuntimeError(f"guest failure marker {marker!r} while waiting for {label}")
        if predicate(text):
            milestones[label] = {"atUtc": utc_now(),
                                 "serialBytes": len(text.encode("utf-8", errors="replace"))}
            note(label, milestones[label])
            return text
        if qac_process.poll() is not None:
            raise RuntimeError(f"QAC run exited before {label}: {qac_process.returncode}")
        time.sleep(0.15)
    raise TimeoutError(f"bounded guest deadline waiting for {label}")


def hmp(command_line):
    return qmp_command("human-monitor-command", {"command-line": command_line})


def capture_screenshot(name):
    path = (screens / name).resolve().as_posix()
    hmp(f'screendump "{path}"')
    note("screenshot-captured", path)
    return path


def safe_host_quit():
    global guest_shutdown
    if qmp_socket is None:
        return
    try:
        status = qmp_command("query-status", timeout=5)
        if status and status.get("status") == "shutdown":
            guest_shutdown = "guest-shutdown-observed"
            note("guest-shutdown-observed", status)
        qmp_command("quit", timeout=10)
        note("host-qmp-quit-sent", {"guestShutdown": guest_shutdown})
    except Exception as exc:
        note("host-qmp-quit-error", str(exc))


def interactive_qmp():
    """Operator-controlled UI phase; all commands continue to use this QMP."""
    print("Interactive QMP: key <keys> | shot <name> | status | shutdown-status | quit-host")
    input_queue = queue.Queue()

    def read_commands():
        while True:
            try:
                input_queue.put(input("s22r31-qmp> "))
            except EOFError:
                input_queue.put(None)
                return

    threading.Thread(target=read_commands, daemon=True).start()
    while qac_process.poll() is None and time.monotonic() < run_deadline:
        try:
            line = input_queue.get(timeout=min(0.5, max(0.05, run_deadline - time.monotonic())))
        except queue.Empty:
            continue
        if line is None:
            note("interactive-input-closed")
            return
        line = line.strip()
        if not line:
            continue
        parts = line.split()
        try:
            if parts[0] == "key" and len(parts) >= 2:
                result = hmp("sendkey " + " ".join(parts[1:]))
                print(result)
            elif parts[0] == "shot" and len(parts) == 2:
                print(capture_screenshot(parts[1] + ".ppm"))
            elif parts[0] == "status":
                print(json.dumps(qmp_command("query-status"), indent=2))
            elif parts[0] == "shutdown-status":
                status = qmp_command("query-status")
                if status and status.get("status") == "shutdown":
                    globals()["guest_shutdown"] = "guest-shutdown-observed"
                    note("guest-shutdown-observed", status)
                print(json.dumps(status, indent=2))
            elif parts[0] == "quit-host":
                safe_host_quit()
                return
            else:
                print("unknown command")
        except Exception as exc:
            print(f"command failed: {exc}")
    if qac_process.poll() is None:
        note("external-deadline-reached-during-interactive-phase")
        safe_host_quit()


run_deadline = time.monotonic() + deadline_seconds
qemu_args = [
    "-machine", "pc,accel=whpx", "-smp", "2", "-m", "2048M",
    "-vga", "std", "-display", "none",
    "-drive", f"if=pflash,format=raw,readonly=on,file={firmware}",
    "-drive", f"if=none,id=releasecdrom,file={iso},media=cdrom,readonly=on,format=raw",
    "-device", "ide-cd,drive=releasecdrom,bootindex=1",
    "-drive", f"if=none,id=userdata,file={data},format=raw,cache=writeback",
    "-device", "ide-hd,drive=userdata,serial=GXOS-DATA-V1",
    "-boot", "order=d", "-net", "none",
    "-serial", f"file:{serial_path}",
    "-D", str(out / "qemu-debug.log"), "-d", "guest_errors,cpu_reset",
    "-rtc", "base=utc,clock=host", "-no-reboot", "-no-shutdown",
    "-monitor", "none", "-qmp", f"tcp:127.0.0.1:{qmp_port},server=on,wait=off",
    "-name", qemu_name, "-S",
]

try:
    qac_preflight()
    require(pathlib.Path(qac).is_file(), "QAC CLI path is missing")
    require(pathlib.Path(qemu).is_file(), "QEMU executable is missing")
    require(pathlib.Path(firmware).is_file(), "UEFI firmware is missing")
    require(sha256(iso) == manifest["isoSha256"], "candidate ISO SHA-256 mismatch")
    require(sha256(firmware) == manifest["qemuFirmwareSha256"], "firmware SHA-256 mismatch")
    require(sha256(data) == manifest["userDataDisposableInitialSha256"],
            "disposable data image differs from the recorded starting copy")
    require(sha256(source_data) == manifest["userDataAcceptedSourceSha256"],
            "accepted source data image changed before guest admission")
    require("DIAGNOSTIC — NOT PUBLIC RELEASE" in
            pathlib.Path(iso).parent.joinpath("README-S22R31.txt").read_text(encoding="utf-8", errors="replace"),
            "diagnostic-only image classification is absent")
    note("artifact-preflight-passed", {"isoSha256": sha256(iso),
                                        "disposableDataSha256": sha256(data),
                                        "qmpPort": qmp_port})

    command = [qac, "run", "--project", manifest["qacProject"], "--mode",
               manifest["qacMode"], "--", qemu] + qemu_args
    with qac_stdout_path.open("wb") as qout, qac_stderr_path.open("wb") as qerr:
        flags = getattr(subprocess, "CREATE_NEW_PROCESS_GROUP", 0)
        qac_process = subprocess.Popen(command, stdout=qout, stderr=qerr,
                                       cwd=str(run), creationflags=flags)
        note("qac-managed-run-started", {"pid": qac_process.pid, "command": command})
        connect_qmp()
        qmp_command("qmp_capabilities")
        qmp_command("query-name")
        paused = qmp_command("query-status")
        blocks = qmp_command("query-block")
        (out / "qmp-query-block.json").write_text(json.dumps(blocks, indent=2) + "\n", encoding="utf-8")
        flattened = json.dumps(blocks).replace("\\\\", "/").casefold()
        require(str(pathlib.Path(iso)).replace("\\", "/").casefold() in flattened,
                "QMP block inventory does not show the candidate ISO")
        require(str(pathlib.Path(data)).replace("\\", "/").casefold() in flattened,
                "QMP block inventory does not show the disposable user-data image")
        require(paused and not paused.get("running"), f"QEMU did not remain paused: {paused}")
        qac_status = qac_text("status")
        require("Managed sessions: 1; queued: 0; blocked: 0" in qac_status and
                "QEMU processes: 1 (0 foreign)" in qac_status,
                f"QAC did not confirm this as its sole managed run: {qac_status}")
        note("paused-qmp-admission-passed", {"status": paused, "blocks": blocks,
                                               "qacStatus": qac_status.strip()})
        qmp_command("cont")
        note("guest-resumed")

        text = wait_for("startup-gate-a", lambda s:
            "[S22R31-GATE-A] startup-mounts-and-app-discovery=PASS" in s, 120)
        require("[VFS] Mounted FAT32 at '/'" in text,
                "Gate A marker appeared without root FAT32 mount evidence")
        require("[USERDATA] mount=ready path=/Documents appData=/AppData" in text,
                "Gate A marker appeared without disposable Documents/AppData mount evidence")
        require("[NATIVE-ELF] App Model package discovered package=PacMan" in text,
                "Gate A marker appeared without PacMan package discovery")
        wait_for("baseline-three-normal-cpl3-cycles",
                 lambda s: "[CPL3] status=passed cycles=3 nonfaulting=1 preemption=verified" in s,
                 45)
        wait_for("s22r30-timer-preemption", lambda s:
                 "[S22R30-WORKLOAD-RESULT]" in s and "status=PASS" in s, 45)
        wait_for("gate-a-complete", lambda s:
                 "[S22R31-GATE-A] mounts=PASS normal-cpl3-cycles=3 result-42=verified "
                 "cr3-restoration=verified frame-accounting=baseline timer-preemption=verified status=PASS" in s,
                 30)
        wait_for("noncooperative-cpl3-entry", lambda s:
                 "[S22R31-WORKLOAD] id=integer-private-counter-loop mode=non-cooperative "
                 "infinite=1 exit-path=none" in s, 15)
        text = wait_for("kernel-cancellation-request", lambda s:
                        "[S22R31-CANCEL] request " in s, 15)
        request = re.search(r"\[S22R31-CANCEL\] request task=(\S+) generation=(\S+).*?progress=(\S+).*?resume=forbidden eoi=complete", text)
        require(request is not None, "cancellation request lacked task/generation/progress/eoi evidence")
        wait_for("off-stack-cancellation-acknowledged", lambda s:
                 "[S22R31-CANCEL] acknowledged " in s and
                 "state=Quiesced" in s and "kernel-CR3=restored" in s and
                 "IRETQ-to-task=0 user-exit-dispatches=0" in s, 20)
        text = wait_for("task-resources-reaped", lambda s:
                        "[S22R31-REAP] result=PASS " in s, 20)
        parse_text = serial_for_marker_parse(text)
        reap = re.search(r"\[S22R31-REAP\] result=PASS task=(\S+) generation=(\S+).*?frames=baseline .*?double-reap=0", parse_text)
        require(reap is not None, "reaper omitted baseline frame/double-reap evidence")
        require((reap.group(1), reap.group(2)) == (request.group(1), request.group(2)),
                "request and reaper task identity/generation differ")
        ack = re.search(r"\[S22R31-CANCEL\] acknowledged task=(\S+) generation=(\S+).*?progress-at-request=(\S+) progress-at-continuation=(\S+)", text)
        require(ack is not None and (ack.group(1), ack.group(2)) == (request.group(1), request.group(2)),
                "acknowledgment did not match the requested task instance")
        require(ack.group(3) == ack.group(4) and int(ack.group(3), 16) > 0,
                "user loop progress was not stable and nonzero across cancellation")
        require("[CPL3] exit task=0x00523100" not in text,
                "terminated task reached its normal exit path")
        text = wait_for("fresh-cpl3-task-and-termination-pass", lambda s:
                        "[S22R31] status=PASS cancellation=kernel-owned noncooperative=1" in s and
                        "fresh-task=0x523200 fresh-result=0x2A" in s and
                        "post-task-cr3=restored frame-accounting=baseline" in s, 30)
        note("gate-b-and-c-passed", {"task": request.group(1), "generation": request.group(2),
                                      "progress": ack.group(3), "reap": reap.group(0)})
        wait_for("desktop-main-loop-after-termination", lambda s:
                 "[KERNEL] Entering main loop (waiting for input)..." in s, 60)
        capture_screenshot("post-termination-desktop.ppm")

        # Gate D's recoverable #PF, #UD, #GP and repeated #PF stages are bounded
        # and start only after Gate C proves a fresh CPL3 task can run.
        wait_for("fault-regression-gate-armed", lambda s:
                 "[CPL3-FAULT-GATE] trigger=CTRL+ALT+D state=ARMED" in s, 20)
        for index, key in enumerate(("d", "u", "g", "p")):
            hmp(f"sendkey ctrl-alt-{key}")
            stage = f"0x{index:02X}"
            text = wait_for(f"fault-stage-{index}-recovered", lambda s, stage=stage:
                            f"[CPL3-FAULT-GATE] diagnostic=complete stage={stage} result=PASS" in s,
                            75)
            require("[CPL3-FAULT] recovered task=" in text and
                    "[CPL3-FAULT] status=passed normal-after-fault=1 preemption=0" in text,
                    f"fault stage {index} lacked task recovery and subsequent normal CPL3 evidence")
            note("fault-stage-passed", {"index": index, "trigger": key, "stage": stage})
        capture_screenshot("post-fault-regressions-desktop.ppm")
        hmp("sendkey meta_l 500")
        time.sleep(1)
        capture_screenshot("start-menu.ppm")
        note("desktop-phase-ready-for-operator-verified-ui", None)
        interactive_qmp()

except Exception as exc:
    failure = str(exc)
    note("runner-failure", failure)
    if qmp_socket is not None:
        safe_host_quit()
    elif qac_process is not None and qac_process.poll() is None:
        # QAC run owns the direct child. Ctrl+Break requests owner-safe cleanup.
        try:
            qac_process.send_signal(signal.CTRL_BREAK_EVENT)
            note("qac-owner-ctrl-break-requested")
        except Exception as signal_error:
            note("qac-owner-ctrl-break-error", str(signal_error))
finally:
    if qac_process is not None and qac_process.poll() is None:
        if qmp_socket is not None:
            safe_host_quit()
        try:
            qac_exit = qac_process.wait(timeout=45)
        except subprocess.TimeoutExpired:
            note("qac-owned-run-exit-timeout")
    elif qac_process is not None:
        qac_exit = qac_process.returncode
    for name, stream in (("qmp-reader", qmp_reader), ("qmp-writer", qmp_writer),
                         ("qmp-socket", qmp_socket)):
        if stream is not None:
            try:
                stream.close()
            except Exception:
                pass
    transcript.close()

if qac_process is not None:
    qac_status = subprocess.run([qac, "status"], capture_output=True, text=True, timeout=20)
    qac_list = subprocess.run([qac, "list"], capture_output=True, text=True, timeout=20)
    qac_queue = subprocess.run([qac, "queue"], capture_output=True, text=True, timeout=20)
    status_text = qac_status.stdout + qac_status.stderr
    list_text = qac_list.stdout + qac_list.stderr
    queue_text = qac_queue.stdout + qac_queue.stderr
    (out / "qac-final-status.txt").write_text(status_text, encoding="utf-8")
    (out / "qac-final-list.txt").write_text(list_text, encoding="utf-8")
    (out / "qac-final-queue.txt").write_text(queue_text, encoding="utf-8")
    reservation_released = (qac_status.returncode == 0 and qac_list.returncode == 0 and
                            qac_queue.returncode == 0 and
                            "Managed sessions: 0; queued: 0; blocked: 0" in status_text and
                            "QEMU processes: 0 (0 foreign)" in status_text and
                            "Reservations: 0" in list_text and "Queued reservations: 0" in queue_text)
else:
    reservation_released = False

source_after = sha256(source_data) if pathlib.Path(source_data).is_file() else "missing"
data_after = sha256(data) if pathlib.Path(data).is_file() else "missing"
serial = serial_text()
guest_abc_pass = ("gate-b-and-c-passed" in [event["event"] for event in events] and
                  "[S22R31] status=PASS cancellation=kernel-owned noncooperative=1" in serial)
gate_d_pass = all(any(event["event"] == "fault-stage-passed" and
                       event["detail"]["index"] == i for event in events) for i in range(4))
result = {
    "schemaVersion": 1,
    "runId": manifest["runId"],
    "startedUtc": started_utc,
    "finishedUtc": utc_now(),
    "sourceCommit": manifest["sourceCommit"],
    "candidateIso": iso,
    "candidateIsoSha256": sha256(iso),
    "qemuArguments": qemu_args,
    "qmpPort": qmp_port,
    "guestShutdown": guest_shutdown,
    "qacCliExitCode": qac_exit,
    "qacReservationReleased": reservation_released,
    "guestCancellationAndFreshTaskGatesPassed": guest_abc_pass,
    "faultRegressionGatePassed": gate_d_pass,
    "acceptedDataSourceSha256Before": manifest["userDataAcceptedSourceSha256"],
    "acceptedDataSourceSha256After": source_after,
    "disposableDataCopySha256Before": manifest["userDataDisposableInitialSha256"],
    "disposableDataCopySha256After": data_after,
    "durableDocumentVerified": False,
    "failure": failure,
    "milestones": milestones,
    "events": events,
}
summary_path.write_text(json.dumps(result, indent=2) + "\n", encoding="utf-8")
print(json.dumps(result, indent=2))
if failure:
    raise SystemExit(1)
