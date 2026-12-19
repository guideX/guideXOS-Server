#!/usr/bin/env python3
"""Bounded QAC-owned guest boot for DOTNET_RECOVERY3 port profiles.

Boots one staged ESP (BOOTX64.EFI, kernel.elf, ramdisk.img) under the guideXOS
QAC coordinator, paused first so the QMP block inventory and the QAC census can
be checked before any guest instruction runs. It waits for the required serial
markers, refuses on any failure marker or CPU reset, keeps the guest running
for a short stability window, captures the desktop, and quits through QMP. It
never launches QEMU outside QAC and requires an otherwise idle QAC lane.

usage: run-recovery3-qac-guest.py <run-directory>
The run directory holds run-manifest.json:
  {"label", "esp", "kernelSha256", "ramdiskSha256", "bootloaderSha256",
   "qacCli", "qemuExecutable", "qemuFirmware", "qemuFirmwareSha256",
   "requiredMarkers": [...], "forbiddenMarkers": [...],
   "bootTimeoutSeconds", "stabilitySeconds"}
Optional (RECOVERY3-R3A4) "interaction": {"clientX", "clientY",
   "focusMarker", "text", "keyTimeoutSeconds"} focuses a managed window with
   one PS/2 click and types text after the required markers and before the
   stability window. Every step waits for guest serial evidence; a QMP
   acknowledgment alone is never accepted.
RECOVERY3-R3A5 adds to "interaction": "keyEvidence": "r3a5-document" (wait for
   Notes' caret-relative R3A5-NOTES-DOC line per key; the R3A4 line exceeds the
   host log bound on the Notes fixture document), "pointerQuietSeconds", and
   "pointerExercise": {"moves", "dx"} (bounded back-and-forth moves inside the
   client area after typing, for per-event arena accounting). Pointer settling
   now requires the final report of each correction move to be its expected
   end position (recovery3_pointer.py); otherwise the run fails without a
   click."""

import hashlib
import json
import pathlib
import re
import signal
import socket
import subprocess
import sys
import time
from datetime import datetime, timezone

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parent))
import recovery3_pointer as rp  # noqa: E402

DEFAULT_FAILURE_MARKERS = (
    "[PageFault]", "[GPF]", "[CPU-FATAL]", "[TLB] Unhandled",
    "[KERNEL] ERROR:", "[TASK-MEMORY] port=disabled", "[TASK-MEMORY] fixture=failed",
    "[EXC] exception-entry-port=FAILED", "[CPL3] foundation=FAILED", "[PRIV] foundation=FAILED",
    "[BOOT-STACK] result=FAIL",
)
MAIN_LOOP = "[KERNEL] Entering main loop (waiting for input)..."


def utc_now():
    return datetime.now(timezone.utc).isoformat()


def sha256(path):
    digest = hashlib.sha256()
    with open(path, "rb") as stream:
        for chunk in iter(lambda: stream.read(1 << 20), b""):
            digest.update(chunk)
    return digest.hexdigest().upper()


def require(condition, message):
    if not condition:
        raise RuntimeError(message)


if len(sys.argv) != 2:
    raise SystemExit(__doc__)

run = pathlib.Path(sys.argv[1]).resolve()
manifest = json.loads((run / "run-manifest.json").read_text(encoding="utf-8"))
out = run / "output"
out.mkdir(parents=True, exist_ok=True)
esp = pathlib.Path(manifest["esp"]).resolve()
qac = manifest["qacCli"]
qemu = manifest["qemuExecutable"]
firmware = manifest["qemuFirmware"]
serial_path = out / "serial.log"
qmp_path = out / "qmp-transcript.jsonl"
boot_timeout = int(manifest.get("bootTimeoutSeconds", 360))
stability = int(manifest.get("stabilitySeconds", 30))
required = list(manifest.get("requiredMarkers", [])) + [MAIN_LOOP]
forbidden = list(DEFAULT_FAILURE_MARKERS) + list(manifest.get("forbiddenMarkers", []))

events, milestones = [], {}
failure = None
qac_process = qmp_socket = qmp_reader = qmp_writer = None
qac_exit = None
transcript = qmp_path.open("w", encoding="utf-8", newline="\n")
def free_port():
    probe = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
    probe.bind(("127.0.0.1", 0))
    port = probe.getsockname()[1]
    probe.close()
    return port


qmp_port = free_port()


def note(name, detail=None):
    event = {"atUtc": utc_now(), "event": name}
    if detail is not None:
        event["detail"] = detail
    events.append(event)
    print(f"[{event['atUtc']}] {name}" + (f" {detail}" if isinstance(detail, str) else ""), flush=True)


def qac_text(command):
    result = subprocess.run([qac, command], capture_output=True, text=True, timeout=20, check=False)
    text = result.stdout + result.stderr
    require(result.returncode == 0, f"QAC {command} failed ({result.returncode}): {text}")
    return text


def qac_idle(prefix):
    status, listing, queue = qac_text("status"), qac_text("list"), qac_text("queue")
    for name, text in (("status", status), ("list", listing), ("queue", queue)):
        (out / f"qac-{prefix}-{name}.txt").write_text(text, encoding="utf-8")
    return (status, listing, queue,
            "Coordinator: Online" in status and "QEMU processes: 0 (0 foreign)" in status and
            "Managed sessions: 0; queued: 0; blocked: 0" in status and
            "Reservations: 0" in listing and "Queued reservations: 0" in queue)


def record(direction, line):
    transcript.write(json.dumps({"timestampUtc": utc_now(), "direction": direction, "line": line},
                                separators=(",", ":")) + "\n")
    transcript.flush()


def qmp(name, arguments=None, timeout=15):
    qmp.next_id += 1
    request = {"execute": name, "id": qmp.next_id}
    if arguments is not None:
        request["arguments"] = arguments
    line = json.dumps(request, separators=(",", ":"))
    record("TX", line)
    qmp_writer.write((line + "\r\n").encode("utf-8"))
    qmp_writer.flush()
    until = time.monotonic() + timeout
    while time.monotonic() < until:
        raw = qmp_reader.readline()
        require(bool(raw), f"QMP disconnected waiting for {name}")
        decoded = raw.decode("utf-8", errors="replace").strip()
        record("RX", decoded)
        response = json.loads(decoded)
        if response.get("id") != qmp.next_id:
            if response.get("event") in ("RESET", "SHUTDOWN"):
                raise RuntimeError(f"guest {response['event']} event: {decoded}")
            continue
        require("error" not in response, f"QMP {name} error: {response.get('error')}")
        return response.get("return")
    raise TimeoutError(f"QMP response timeout for {name}")


qmp.next_id = 0


def connect_qmp(timeout=60):
    global qmp_socket, qmp_reader, qmp_writer
    until = time.monotonic() + timeout
    error = None
    while time.monotonic() < until:
        require(qac_process.poll() is None, f"QAC run exited before QMP connected: {qac_process.returncode}")
        try:
            qmp_socket = socket.create_connection(("127.0.0.1", qmp_port), timeout=2)
            qmp_socket.settimeout(30)
            qmp_reader = qmp_socket.makefile("rb")
            qmp_writer = qmp_socket.makefile("wb")
            greeting = qmp_reader.readline()
            require(bool(greeting), "QMP closed before its greeting")
            record("RX", greeting.decode("utf-8", errors="replace").strip())
            return
        except OSError as exc:
            error = str(exc)
            time.sleep(0.25)
    raise TimeoutError(f"QMP did not become ready: {error}")


def serial_text():
    try:
        return serial_path.read_text(encoding="utf-8", errors="replace")
    except FileNotFoundError:
        return ""


reset_baseline = None


def reset_count():
    log = out / "qemu-debug.log"
    if not log.is_file():
        return 0
    return log.read_text(encoding="utf-8", errors="replace").count("CPU Reset")


def check_failures(text):
    global reset_baseline
    for marker in forbidden:
        if marker in text:
            raise RuntimeError(f"guest failure marker {marker!r}")
    # QEMU logs its own power-on resets before the firmware runs. Record the
    # count when the kernel first speaks; any later reset (triple fault under
    # -no-reboot) is a failure.
    if "[KERNEL]" in text:
        if reset_baseline is None:
            reset_baseline = reset_count()
            note("reset-baseline", str(reset_baseline))
        elif reset_count() > reset_baseline:
            raise RuntimeError("CPU reset after the kernel started")


def wait_for(label, marker, deadline):
    while time.monotonic() < deadline:
        text = serial_text()
        check_failures(text)
        if marker in text:
            milestones[label] = {"atUtc": utc_now(), "serialBytes": len(text)}
            note(label)
            return text
        require(qac_process.poll() is None, f"QAC run exited before {label}: {qac_process.returncode}")
        time.sleep(0.25)
    raise TimeoutError(f"bounded deadline waiting for {label}: {marker!r}")


def safe_quit():
    if qmp_socket is None:
        return
    try:
        qmp("quit", timeout=10)
        note("host-qmp-quit-sent")
    except Exception as exc:  # the guest may already be gone
        note("host-qmp-quit-error", str(exc))


interaction_summary = None


def input_events(events):
    for event in events:
        qmp("input-send-event", {"events": [event]})
        # QEMU acknowledges before the guest services the PS/2 IRQ; keep the
        # bounded yield the C136/C153 runners used so events stay ordered.
        time.sleep(0.3)


def rel_move(dx, dy):
    input_events([{"type": "rel", "data": {"axis": axis, "value": step}}
                  for axis, step in rp.split_steps(dx, dy)])


def wait_serial(label, pattern, after, timeout):
    until = time.monotonic() + timeout
    regex = re.compile(pattern, re.MULTILINE)
    while time.monotonic() < until:
        text = serial_text()
        check_failures(text)
        found = regex.search(text, after)
        if found:
            milestones[label] = {"atUtc": utc_now(), "serialBytes": len(text)}
            note(label)
            return text, found
        require(qac_process.poll() is None, f"QAC run exited before {label}: {qac_process.returncode}")
        time.sleep(0.1)
    raise TimeoutError(f"bounded deadline waiting for {label}: {pattern!r}")


POINTER = rp.POINTER


def wait_pointer_settled(label, after, timeout, quiet=1.0, expected=None):
    """Return the settled guest pointer position for one move.

    A relative move is split into steps of at most 40 units, and the kernel
    reports every step that lands in the client area, so the first report
    after a move is an intermediate position (the R3A4 guest run read it and
    steered the pointer out of the window). Reports before `after` belong to
    earlier moves and are ignored. The move has settled when the last report
    is the expected end (when known) and no new report has arrived for
    `quiet` seconds. If the deadline passes first, or the final report never
    arrives, recovery3_pointer.PointerError is raised and nothing is clicked."""
    until = time.monotonic() + timeout
    seen, quiet_until = 0, None
    while time.monotonic() < until:
        text = serial_text()
        check_failures(text)
        require(qac_process.poll() is None, f"QAC run exited before {label}: {qac_process.returncode}")
        reports = rp.pointer_reports(text, after)
        if len(reports) != seen:
            seen, quiet_until = len(reports), time.monotonic() + quiet
        state, last = rp.settle_state(reports, expected)
        if state == "final" and time.monotonic() >= quiet_until:
            milestones[label] = {"atUtc": utc_now(), "serialBytes": len(text)}
            note(label, f"{last[0]},{last[1]} reports={len(reports)}")
            return last, len(reports)
        time.sleep(0.1)
    rp.settled_position(rp.pointer_reports(serial_text(), after), expected)
    raise rp.PointerError(f"pointer reports did not settle for {label}")


def ppm_diff(first, second):
    def load(path):
        data = path.read_bytes()
        parts, index = [], 0
        while len(parts) < 4:
            while data[index:index + 1].isspace():
                index += 1
            if data[index:index + 1] == b"#":
                index = data.index(b"\n", index) + 1
                continue
            start = index
            while not data[index:index + 1].isspace():
                index += 1
            parts.append(data[start:index])
        require(parts[0] == b"P6", f"{path.name} is not a binary PPM")
        return int(parts[1]), int(parts[2]), data[index + 1:]
    w1, h1, a = load(first)
    w2, h2, b = load(second)
    require((w1, h1) == (w2, h2), "screenshots differ in size")
    changed, box = 0, None
    for offset in range(0, min(len(a), len(b)), 3):
        if a[offset:offset + 3] != b[offset:offset + 3]:
            changed += 1
            pixel = offset // 3
            x, y = pixel % w1, pixel // w1
            box = [x, y, x, y] if box is None else [min(box[0], x), min(box[1], y), max(box[2], x), max(box[3], y)]
    return {"width": w1, "height": h1, "changedPixels": changed, "boundingBox": box}


def run_interaction(spec):
    global interaction_summary
    text = spec["text"]
    for character in text:
        require(character in rp.QCODES, f"interaction text has an unsupported character {character!r}")
    key_timeout = int(spec.get("keyTimeoutSeconds", 20))
    quiet = float(spec.get("pointerQuietSeconds", 1.0))
    document_evidence = spec.get("keyEvidence") == "r3a5-document"
    target = (int(spec["clientX"]), int(spec["clientY"]))
    summary = {"text": text, "target": list(target), "pointerReports": []}
    interaction_summary = summary
    note("interaction-start")
    # A relative PS/2 nudge makes the kernel report the pointer in the
    # managed window's client coordinates; later moves are exact deltas.
    start = len(serial_text())
    rel_move(1, 1)
    cursor, reports = wait_pointer_settled("interaction-pointer-calibrated", start, 20, quiet)
    summary["pointerReports"].append({"settled": list(cursor), "reports": reports})
    for _attempt in range(3):
        if rp.within(cursor, target):
            break
        dx, dy = rp.plan_move(cursor, target)
        expected = (cursor[0] + dx, cursor[1] + dy)
        start = len(serial_text())
        rel_move(dx, dy)
        cursor, reports = wait_pointer_settled("interaction-pointer-moved", start, 20, quiet, expected)
        summary["pointerReports"].append({"move": [dx, dy], "expected": list(expected),
                                          "settled": list(cursor), "reports": reports})
    # Never click unless the guest's own settled report is on the target.
    require(rp.within(cursor, target), f"pointer did not reach the client target {target}: {cursor}")
    start = len(serial_text())
    input_events([{"type": "btn", "data": {"button": "left", "down": True}},
                  {"type": "btn", "data": {"button": "left", "down": False}}])
    wait_serial("interaction-editor-focused", re.escape(spec["focusMarker"]), start, 15)
    time.sleep(1.0)
    qmp("human-monitor-command", {"command-line": f'screendump "{(out / "before-typing.ppm").as_posix()}"'})
    summary["keys"] = []
    for index, character in enumerate(text):
        start = len(serial_text())
        input_events(rp.key_events(character))
        _, kernel = wait_serial(f"interaction-key-{index}-delivered",
                                r"^\[C116-NATIVE-INPUT\] kind=key-char value=%08X shift=[0-9A-F]{8} result=PASS" % ord(character),
                                start, key_timeout)
        if document_evidence:
            pattern = rp.document_evidence_pattern(character)
        else:
            pattern = r"^\[C102-MANAGED-OUTPUT\] R3A4-NOTES-INPUT seq=\d+ kind=key-char value=%d route=\S+ .*$" % ord(character)
        _, editor = wait_serial(f"interaction-key-{index}-notes", pattern, start, key_timeout)
        summary["keys"].append({"character": character, "events": len(rp.key_events(character)),
                                "kernel": kernel.group(0).strip(), "notes": editor.group(0).strip()})
    time.sleep(1.0)
    qmp("human-monitor-command", {"command-line": f'screendump "{(out / "after-typing.ppm").as_posix()}"'})
    summary["screenDiff"] = ppm_diff(out / "before-typing.ppm", out / "after-typing.ppm")
    note("interaction-typed", json.dumps(summary["screenDiff"]))
    exercise = spec.get("pointerExercise")
    if exercise:
        # Bounded back-and-forth moves inside the document area; each must
        # settle on its expected end. Used only for arena accounting.
        moves, step = int(exercise["moves"]), int(exercise["dx"])
        require(0 < moves <= 32 and 0 < step <= rp.STEP, "pointerExercise is out of bounds")
        summary["exercise"] = []
        for index in range(moves):
            dx = step if index % 2 == 0 else -step
            expected = (cursor[0] + dx, cursor[1])
            start = len(serial_text())
            rel_move(dx, 0)
            cursor, reports = wait_pointer_settled(f"interaction-exercise-{index}", start, 20, quiet, expected)
            summary["exercise"].append(list(cursor))
    note("interaction-complete")

qemu_args = [
    "-accel", "tcg", "-machine", "pc", "-smp", "1", "-m", "1024M",
    "-drive", f"if=pflash,format=raw,readonly=on,file={firmware}",
    "-drive", f"file=fat:rw:{esp},format=raw,if=ide,index=0",
    "-vga", "std", "-display", "none",
    "-serial", f"file:{serial_path}",
    "-D", str(out / "qemu-debug.log"), "-d", "guest_errors,cpu_reset",
    "-qmp", f"tcp:127.0.0.1:{qmp_port},server=on,wait=off",
    "-boot", "order=c", "-no-reboot", "-no-shutdown", "-rtc", "base=utc,clock=host",
    "-name", f"guideXOS-DOTNET-{manifest['label']}", "-S",
]
# Optional diagnostic: a gdbstub plus a batch gdb script attached while the
# guest is still paused (for example a write watchpoint). Not used by
# qualification manifests.
gdb_commands = list(manifest.get("gdbCommands", []))
gdb_process = None
if gdb_commands:
    gdb_port = free_port()
    qemu_args += ["-gdb", f"tcp:127.0.0.1:{gdb_port}"]
    gdb_script = out / "gdb-commands.txt"
    gdb_script.write_text("\n".join([f"target remote 127.0.0.1:{gdb_port}"] + gdb_commands) + "\n",
                          encoding="utf-8")
started = utc_now()
artifacts = {}

try:
    status, listing, queue, idle = qac_idle("before")
    require(idle, "QAC lane is not idle; no guest was launched")
    note("exclusive-qac-lane-verified")
    for key, path in (("bootloader", esp / "EFI" / "BOOT" / "BOOTX64.EFI"),
                      ("kernel", esp / "kernel.elf"), ("ramdisk", esp / "ramdisk.img")):
        require(path.is_file(), f"ESP is missing {path}")
        artifacts[key] = sha256(path)
        require(artifacts[key] == manifest[key + "Sha256"].upper(), f"{key} SHA-256 differs from the manifest")
    require(sha256(firmware) == manifest["qemuFirmwareSha256"].upper(), "firmware SHA-256 differs")
    note("artifact-preflight-passed", json.dumps(artifacts))

    command = [qac, "run", "--project", "guideXOSServer", "--mode", "acceptance", "--", qemu] + qemu_args
    (out / "qac-run-arguments.json").write_text(json.dumps(command, indent=2) + "\n", encoding="utf-8")
    with (out / "qac-run.stdout.log").open("wb") as qout, (out / "qac-run.stderr.log").open("wb") as qerr:
        qac_process = subprocess.Popen(command, stdout=qout, stderr=qerr, cwd=str(run),
                                       creationflags=getattr(subprocess, "CREATE_NEW_PROCESS_GROUP", 0))
        note("qac-managed-run-started", str(qac_process.pid))
        connect_qmp()
        qmp("qmp_capabilities")
        paused = qmp("query-status")
        blocks = qmp("query-block")
        (out / "qmp-query-block.json").write_text(json.dumps(blocks, indent=2) + "\n", encoding="utf-8")
        require(paused and not paused.get("running"), f"QEMU did not stay paused: {paused}")
        # vvfat reports the directory inside a nested json: filename, so the
        # path can be escaped more than once; compare with separators collapsed.
        flat = re.sub(r"[\\/]+", "/", json.dumps(blocks)).casefold()
        require(re.sub(r"[\\/]+", "/", str(esp)).casefold() in flat and "vvfat" in flat,
                "QMP block inventory does not show the staged ESP")
        active = qac_text("status")
        require("Managed sessions: 1; queued: 0; blocked: 0" in active and "QEMU processes: 1 (0 foreign)" in active,
                f"QAC did not confirm this as its sole managed run: {active}")
        (out / "qac-active-status.txt").write_text(active, encoding="utf-8")
        note("paused-admission-passed")
        if gdb_commands:
            gdb_log = (out / "gdb.log").open("wb")
            gdb_process = subprocess.Popen([manifest.get("gdbExecutable", "gdb"), "-nx", "-batch", "-x", str(gdb_script)],
                                           stdout=gdb_log, stderr=subprocess.STDOUT, cwd=str(out))
            time.sleep(5)
            note("gdb-attached", str(gdb_process.pid))
        qmp("cont")
        note("guest-resumed")

        deadline = time.monotonic() + boot_timeout
        for index, marker in enumerate(required):
            wait_for(f"marker-{index}", marker, deadline)
        if manifest.get("interaction"):
            run_interaction(manifest["interaction"])
        stable_until = time.monotonic() + stability
        while time.monotonic() < stable_until:
            check_failures(serial_text())
            require(qac_process.poll() is None, "QAC run exited during the stability window")
            time.sleep(0.5)
        state = qmp("query-status")
        require(state and state.get("running") and state.get("status") == "running",
                f"guest not running after the stability window: {state}")
        note("stability-window-passed", json.dumps(state))
        qmp("human-monitor-command", {"command-line": f'screendump "{(out / "desktop.ppm").as_posix()}"'})
        note("desktop-screenshot-captured")
        safe_quit()
except Exception as exc:
    failure = str(exc)
    note("runner-failure", failure)
    if qmp_socket is not None:
        # Guest still present (timeout or failure marker): record where it is
        # before quitting. Best effort; a guest that already shut down fails
        # here and is noted.
        try:
            qmp("human-monitor-command", {"command-line": f'screendump "{(out / "failure.ppm").as_posix()}"'})
            for i in range(3):
                regs = qmp("human-monitor-command", {"command-line": "info registers"})
                (out / f"failure-registers-{i}.txt").write_text(regs, encoding="utf-8")
                time.sleep(1)
            rsp = re.search(r"RSP=([0-9a-fA-F]{16})", regs)
            if rsp:
                stack = qmp("human-monitor-command", {"command-line": f"x /64gx 0x{rsp.group(1)}"})
                (out / "failure-stack.txt").write_text(stack, encoding="utf-8")
            # Optional manifest list of [address, qwords] ranges to dump.
            for index, (address, qwords) in enumerate(manifest.get("diagnosticMemory", [])):
                dump = qmp("human-monitor-command", {"command-line": f"x /{int(qwords)}gx {address}"})
                (out / f"failure-memory-{index}.txt").write_text(dump, encoding="utf-8")
            note("failure-state-captured")
        except Exception as capture_error:
            note("failure-capture-error", str(capture_error))
    if qmp_socket is not None:
        safe_quit()
    elif qac_process is not None and qac_process.poll() is None:
        try:
            qac_process.send_signal(signal.CTRL_BREAK_EVENT)
            note("qac-owner-ctrl-break-requested")
        except Exception as signal_error:
            note("qac-owner-ctrl-break-error", str(signal_error))
finally:
    if gdb_process is not None:
        try:
            gdb_process.wait(timeout=10)
        except subprocess.TimeoutExpired:
            gdb_process.kill()
            note("gdb-killed")
    if qac_process is not None:
        try:
            qac_exit = qac_process.wait(timeout=60)
        except subprocess.TimeoutExpired:
            note("qac-owned-run-exit-timeout")
    for stream in (qmp_reader, qmp_writer, qmp_socket):
        if stream is not None:
            try:
                stream.close()
            except Exception:
                pass
    transcript.close()

released = False
try:
    released = qac_idle("after")[3]
except Exception as exc:
    note("qac-final-census-error", str(exc))
serial = serial_text()
summary = {
    "schema": "GUIDEXOS_DOTNET_RECOVERY3_QAC_GUEST_V1",
    "label": manifest["label"],
    "startedUtc": started,
    "finishedUtc": utc_now(),
    "esp": str(esp),
    "artifactSha256": artifacts,
    "qemuArguments": qemu_args,
    "qacCliExitCode": qac_exit,
    "qacReservationReleased": released,
    "requiredMarkers": required,
    "markersSeen": {m: (m in serial) for m in required},
    "taskMemoryLines": [l for l in serial.splitlines() if "[TASK-MEMORY]" in l],
    "failure": failure,
    "interaction": interaction_summary,
    "milestones": milestones,
    "events": events,
    "result": "PASS" if failure is None and released and all(m in serial for m in required) else "FAIL",
}
(run / "execution-summary.json").write_text(json.dumps(summary, indent=2) + "\n", encoding="utf-8")
print(f"RECOVERY3_QAC_GUEST={summary['result']} label={manifest['label']} released={released}")
raise SystemExit(0 if summary["result"] == "PASS" else 1)
