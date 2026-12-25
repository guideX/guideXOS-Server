#!/usr/bin/env python3
"""Run calibrated SECURITY3H3R1 guests through exclusive QAC admission."""
from __future__ import annotations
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
BASE = ROOT / "out/validation/security3h3r1"
spec = importlib.util.spec_from_file_location(
    "supervisor", ROOT / "scripts/run-security3h2-guest.py")
q = importlib.util.module_from_spec(spec)
spec.loader.exec_module(q)
q.BASE = BASE

BEGIN = "[SECURITY3G-R6-WORKLOAD-BEGIN]"
END = "[SECURITY3G-R6-WORKLOAD-END]"
AVAILABLE = re.compile(
    r"\[SECURITY3H3\] displayed target=0x([0-9A-Fa-f]+) "
    r"health=0x00000004 policy=0x00000000")
REQUEST = re.compile(
    r"\[SECURITY3H3\] desktop request input target=0x([0-9A-Fa-f]+) "
    r"generation=0x([0-9A-Fa-f]+) result=0x([0-9A-Fa-f]+)")
RECEIVED = re.compile(
    r"\[SECURITY3H3R1\] application received request boundary=recovery_poll "
    r"target=0x([0-9A-Fa-f]+) generation=0x([0-9A-Fa-f]+) "
    r"schedulerGeneration=0x([0-9A-Fa-f]+) token=0x([0-9A-Fa-f]+) "
    r"tokenGeneration=0x([0-9A-Fa-f]+) createdTick=0x([0-9A-Fa-f]+) "
    r"deadlineTick=0x([0-9A-Fa-f]+)")
MOUSE = re.compile(
    r"\[SECURITY3H3R1\] desktop mouse dispatch event=0x([0-9A-Fa-f]+) "
    r"x=0x([0-9A-Fa-f]+) y=0x([0-9A-Fa-f]+) buttons=0x([0-9A-Fa-f]+)")
KEY = re.compile(r"\[SECURITY3H3R1\] desktop key dispatch key=0x([0-9A-Fa-f]+)")


def sha(path):
    return q.sha(path)


def append_jsonl(path, value):
    with path.open("a", encoding="utf-8") as f:
        f.write(json.dumps(value, default=str) + "\n")


def main():
    candidate = BASE / "candidate-v3"
    manifest_path = BASE / "candidate-v3-manifest.json"
    manifest = json.loads(manifest_path.read_text(encoding="utf-8"))
    if q.tree(candidate / "ESP") != (
            manifest["espTreeSha256"], manifest["espFileCount"]):
        raise RuntimeError("Candidate ESP hash mismatch")
    for key, path in (("varsSha256", candidate / "vars.fd"),
                      ("kernelSha256", candidate / "ESP/kernel.elf"),
                      ("fixtureSha256", candidate / "ESP/Apps/SchedulerPreemptionPilot/bin/amd64/schedulerpreemptionpilot.elf"),
                      ("qemuSha256", q.QEMU), ("codeSha256", q.CODE)):
        if sha(path) != manifest[key]:
            raise RuntimeError(f"{key} mismatch")

    def run_once(label, request_offset_ms=None):
        run = BASE / "runs" / (
            datetime.now(timezone.utc).strftime("%Y%m%dT%H%M%SZ") +
            f"-{label}-" + uuid.uuid4().hex[:8])
        run.mkdir(parents=True)

        def save(name, value):
            (run / name).write_text(
                json.dumps(value, indent=2, default=str) + "\n",
                encoding="utf-8")

        first = q.snapshot()
        save("qac-preflight.json", first)
        if not first["eligible"]:
            save("result.json", {"status": "QAC_DEFERRED", "admitted": False,
                                  "preflight": first})
            return {"run": str(run), "deferred": True}

        shutil.copytree(candidate / "ESP", run / "ESP")
        shutil.copyfile(candidate / "vars.fd", run / "vars.fd")
        initial_vars_hash = sha(run / "vars.fd")
        q.PORT = q.select_qmp_port()
        serial = run / "serial.log"
        args = ["-name", f"SECURITY3H3R1-{label}", "-machine", "pc,accel=tcg",
                "-smp", "1", "-m", "1024M", "-cpu", "max",
                "-drive", f"if=pflash,format=raw,unit=0,file={q.CODE},readonly=on",
                "-drive", f"if=pflash,format=raw,unit=1,file={run / 'vars.fd'}",
                "-drive", f"format=raw,file=fat:rw:{run / 'ESP'}", "-boot", "menu=off",
                "-object", "rng-builtin,id=rng0",
                "-device", "virtio-rng-pci,rng=rng0,disable-modern=on,max-bytes=1024,period=1000",
                "-display", "none", "-monitor", "none", "-net", "none",
                "-serial", f"file:{serial}", "-qmp",
                f"tcp:127.0.0.1:{q.PORT},server=on,wait=off",
                "-no-reboot", "-d", "guest_errors", "-D", str(run / "qemu-debug.log")]
        final_preflight = q.snapshot()
        save("qac-final-preflight.json", final_preflight)
        if not final_preflight["eligible"]:
            save("result.json", {"status": "QAC_DEFERRED", "admitted": False,
                                  "preflight": final_preflight})
            return {"run": str(run), "deferred": True}
        save("launch.json", {
            "label": label, "candidateManifest": manifest,
            "arguments": args, "qemu": str(q.QEMU),
            "qmpEndpoint": f"127.0.0.1:{q.PORT}",
            "freshRunVarsInitialSha256": initial_vars_hash})

        row = None
        monitor = None
        qac_process = None
        quit_sent = False
        error = None
        input_records = run / "input-dispatch-evidence.jsonl"
        start_host = None
        end_host = None
        click_was_sent = False
        request_during = False
        request_after = False

        def content():
            return serial.read_text(encoding="utf-8", errors="replace") if serial.exists() else ""

        def interval_active(text=None):
            text = content() if text is None else text
            begin_at = text.find(BEGIN)
            end_at = text.find(END)
            return begin_at >= 0 and (end_at < 0 or end_at < begin_at)

        def wait_for(pattern, timeout=45, after=0, fail_on_guest_failure=True):
            deadline = time.monotonic() + timeout
            compiled = re.compile(pattern) if isinstance(pattern, str) else pattern
            while time.monotonic() < deadline and qac_process.poll() is None:
                text = content()
                if fail_on_guest_failure and (
                        "[SECURITY3H3] diagnostic admission prerequisites unavailable" in text or
                        "[SECURITY3H3] fixture returned FAIL" in text):
                    raise RuntimeError("Diagnostic admission or fixture launch failed")
                match = compiled.search(text, after)
                if match:
                    return match
                time.sleep(0.1)
            raise RuntimeError("Guest evidence timeout: " + str(pattern))

        def input_command(kind, events, dispatch_pattern, timeout=2.0):
            if not monitor:
                raise RuntimeError("QMP is not admitted and owned")
            text_before = content()
            command_id = monitor.next_id
            sent_at = datetime.now(timezone.utc).isoformat()
            during = interval_active(text_before)
            monitor.command("input-send-event", {"events": events})
            dispatch = None
            try:
                dispatch = wait_for(dispatch_pattern, timeout, len(text_before),
                                    fail_on_guest_failure=False)
            except RuntimeError:
                pass
            text_after = content()
            matched = bool(dispatch)
            during_dispatch = bool(dispatch and interval_active(text_after) and
                                   text_after.find(BEGIN) < dispatch.start() and
                                   (text_after.find(END) < 0 or dispatch.start() < text_after.find(END)))
            record = {
                "kind": kind, "qmpCommandId": command_id,
                "qmpSentAtUtc": sent_at,
                "qmpAcknowledgement": "received",
                "dispatchObserved": matched,
                "dispatchDuringMeasuredInterval": during_dispatch,
                "guestSerialOffset": dispatch.start() if dispatch else None,
                "guestDispatch": dispatch.group(0) if dispatch else None,
                "measuredIntervalActiveAtSend": during}
            append_jsonl(input_records, record)
            return record

        def point(name):
            match = wait_for(
                re.compile(r"\[SECURITY3H3\] point " + re.escape(name) +
                           r" x=0x([0-9A-Fa-f]+) y=0x([0-9A-Fa-f]+)"), 20,
                fail_on_guest_failure=False)
            return int(match.group(1), 16), int(match.group(2), 16)

        def current_pointer():
            matches = list(re.finditer(
                r"\[SECURITY3H3\] desktop pointer x=0x([0-9A-Fa-f]+) "
                r"y=0x([0-9A-Fa-f]+) buttons=0x([0-9A-Fa-f]+)", content()))
            if matches:
                return int(matches[-1].group(1), 16), int(matches[-1].group(2), 16)
            return point("initial-pointer")

        def move(target):
            for _ in range(100):
                x, y = current_pointer()
                dx, dy = target[0] - x, target[1] - y
                if abs(dx) <= 2 and abs(dy) <= 2:
                    return
                events = []
                for axis, delta in (("x", dx), ("y", dy)):
                    if delta:
                        events.append({"type": "rel", "data": {
                            "axis": axis, "value": max(-48, min(48, delta))}})
                input_command("mouse-move", events, MOUSE)
            raise RuntimeError("Pointer did not reach the requested target")

        def click(target):
            move(target)
            press = input_command("mouse-left-down", [{"type": "btn", "data": {
                "button": "left", "down": True}}], MOUSE)
            release = input_command("mouse-left-up", [{"type": "btn", "data": {
                "button": "left", "down": False}}], MOUSE)
            time.sleep(0.15)
            return press, release

        def screenshot(name):
            monitor.command("screendump", {"filename": str(run / name), "format": "png"})

        with (run / "qac-run.log").open("w", encoding="utf-8") as qac_log:
            qac_process = subprocess.Popen(
                [str(q.QAC), "run", "--project", "guideXOServer", "--mode", "acceptance",
                 "--", str(q.QEMU), *args],
                stdout=qac_log, stderr=subprocess.STDOUT)
            try:
                deadline = time.monotonic() + 180
                while time.monotonic() < deadline and qac_process.poll() is None:
                    listing = q.qac(["list"])
                    row = q.owned_row(listing["stdout"], qac_process.pid) if listing["exitCode"] == 0 else None
                    if row and row["state"].lower() in ("queued", "waiting", "blocked"):
                        own_cancel = q.qac(["cancel", row["id"]])
                        save("qac-owned-request-cancelled.json", own_cancel)
                        raise RuntimeError("This run's QAC request queued; cancelled only the owned request and deferred")
                    if row and row["state"].lower() == "running" and row["childPid"] and \
                            q.netstat_listeners(q.PORT) == [row["childPid"]]:
                        verify = lambda: q.verify_owner(row["id"], qac_process.pid, row["childPid"])
                        monitor = q.QMP(q.PORT, run / "qmp-transcript.jsonl", verify)
                        save("qac-owned.json", verify())
                        break
                    time.sleep(0.4)
                if not monitor:
                    raise RuntimeError("Exclusive QAC ownership or QMP endpoint unavailable")

                wait_for(r"\[SECURITY3H3\] authenticated diagnostic session and PS2 pointer ready", 90)
                wait_for(r"App Model package discovered .*id=com\.guidexos\.schedulerpreemptionpilot", 60)
                begin = wait_for(re.escape(BEGIN), 90)
                start_host = time.monotonic()
                save("measured-interval-start.json", {
                    "marker": BEGIN, "serialOffset": begin.start(),
                    "observedAtUtc": datetime.now(timezone.utc).isoformat(),
                    "requestScheduleOffsetMs": request_offset_ms})

                click(point("start"))
                click(point("control-panel"))
                click(point("recovery-icon"))
                request_point = point("request")
                available = wait_for(AVAILABLE, 55, fail_on_guest_failure=False)
                save("recovery-ui-available.json", {
                    "target": available.group(1), "serialOffset": available.start(),
                    "duringMeasuredInterval": interval_active(content())})

                # Send keyboard input while the Recovery UI is visible. On the
                # existing path it may remain buffered until a cooperative yield.
                key_record = input_command("keyboard-tab", [
                    {"type": "key", "data": {"key": {"type": "qcode", "data": "tab"}, "down": True}},
                    {"type": "key", "data": {"key": {"type": "qcode", "data": "tab"}, "down": False}}], KEY, 1.0)

                if request_offset_ms is None:
                    if interval_active():
                        wait_for(re.escape(END), 70, fail_on_guest_failure=False)
                else:
                    target_time = start_host + request_offset_ms / 1000.0
                    while time.monotonic() < target_time and interval_active():
                        time.sleep(min(0.1, target_time - time.monotonic()))

                text_now = content()
                request_during = interval_active(text_now)
                click_was_sent = True
                click(request_point)
                request_matches = list(REQUEST.finditer(content()))
                if request_matches:
                    request_match = request_matches[-1]
                    begin_at = content().find(BEGIN)
                    end_at = content().find(END, begin_at + len(BEGIN))
                    request_during = begin_at < request_match.start() and (
                        end_at < 0 or request_match.start() < end_at)
                    request_after = not request_during
                else:
                    request_during = False
                    request_after = False

                try:
                    wait_for(r"\[SECURITY3H3R1\] application received request boundary=recovery_poll", 25,
                             fail_on_guest_failure=False)
                except RuntimeError:
                    pass
                request_matches = list(REQUEST.finditer(content()))
                if request_matches:
                    request_match = request_matches[-1]
                    begin_at = content().find(BEGIN)
                    end_at = content().find(END, begin_at + len(BEGIN))
                    request_during = begin_at < request_match.start() and (
                        end_at < 0 or request_match.start() < end_at)
                    request_after = not request_during

                if not request_matches and qac_process.poll() is None:
                    # A late request may still let the fixture complete normally,
                    # but it remains explicitly ineligible for combined acceptance.
                    if not re.search(re.escape(END), content()):
                        wait_for(re.escape(END), 60, fail_on_guest_failure=False)
                    wait_for(AVAILABLE, 20, fail_on_guest_failure=False)
                    text_before = content()
                    click_was_sent = True
                    click(request_point)
                    late_requests = list(REQUEST.finditer(content()))
                    if late_requests:
                        request_matches = late_requests
                        request_match = late_requests[-1]
                        begin_at = content().find(BEGIN)
                        end_at = content().find(END, begin_at + len(BEGIN))
                        request_during = begin_at < request_match.start() and end_at >= 0 and request_match.start() < end_at
                        request_after = not request_during
                    save("late-request-fallback.json", {
                        "used": True, "serialOffsetBefore": len(text_before),
                        "requestCreatedAfterMeasuredInterval": request_after})

                if request_matches:
                    created = request_matches[-1]
                    if not request_after:
                        wait_for(RECEIVED, 12, fail_on_guest_failure=False)
                    else:
                        wait_for(RECEIVED, 20, fail_on_guest_failure=False)
                    screenshot("acknowledged-waiting-for-progress.png")
                    wait_for(r"\[SECURITY3H3\] recovery confirmed target=0x", 15,
                             fail_on_guest_failure=False)
                    screenshot("recovered-after-progress.png")
                wait_for(r"\[SECURITY3H3\] fixture returned (?:PASS|FAIL)", 45,
                         fail_on_guest_failure=False)
                # Capture a real keyboard-to-desktop dispatch if the key was
                # buffered until the diagnostic launch returns to the main loop.
                if not key_record["dispatchObserved"]:
                    try:
                        late_key = wait_for(KEY, 5, fail_on_guest_failure=False)
                        key_record["lateDesktopDispatchSerialOffset"] = late_key.start()
                        key_record["desktopDispatchAfterMeasuredInterval"] = True
                        save("keyboard-dispatch-after-interval.json", key_record)
                    except RuntimeError:
                        pass
                screenshot("desktop-after-fixture.png")
                monitor.command("quit")
                quit_sent = True
                qac_process.wait(timeout=30)
            except Exception as exc:
                error = str(exc)
                if not monitor and row and qac_process.poll() is None:
                    try:
                        verify = lambda: q.verify_owner(row["id"], qac_process.pid, row["childPid"])
                        save("qac-owned.json", verify())
                        monitor = q.QMP(q.PORT, run / "qmp-transcript.jsonl", verify)
                    except Exception as reconnect:
                        error += "; owned QMP reconnect failed: " + str(reconnect)
                if monitor and qac_process.poll() is None:
                    try:
                        monitor.command("quit")
                        quit_sent = True
                        qac_process.wait(timeout=30)
                    except Exception as cleanup:
                        error += "; owned guest cleanup failed: " + str(cleanup)
            finally:
                if monitor:
                    monitor.close()

        after = q.snapshot()
        save("qac-final.json", after)
        release = q.qac(["inspect", row["id"]]) if row else None
        try:
            release_record = json.loads(release["stdout"]) if release and release["exitCode"] == 0 else {}
        except (ValueError, TypeError):
            release_record = {}
        serial_text = content()
        lines = serial_text.splitlines()
        marker_offsets = {}
        for name, marker in (("measuredBegin", BEGIN), ("measuredEnd", END),
                             ("requestCreation", "[SECURITY3H3] desktop request input"),
                             ("requestDelivery", "[SECURITY3H3R1] application received request"),
                             ("acknowledgement", "[SECURITY3H3] application acknowledgement=accepted"),
                             ("progress", "[SECURITY3H3] recovery confirmed")):
            offset = serial_text.find(marker)
            marker_offsets[name] = {"byteOffset": offset,
                                    "line": serial_text.count("\n", 0, max(offset, 0)) + 1 if offset >= 0 else None}
        save("serial-marker-offsets.json", marker_offsets)

        begin_at = serial_text.find(BEGIN)
        end_at = serial_text.find(END, begin_at + len(BEGIN)) if begin_at >= 0 else -1
        request_records = list(REQUEST.finditer(serial_text))
        received_records = list(RECEIVED.finditer(serial_text))
        accepted_at = serial_text.find("[SECURITY3H3] application acknowledgement=accepted")
        confirmed_at = serial_text.find("[SECURITY3H3] recovery confirmed")
        preemption = re.search(
            r"\[NATIVE-ELF-PREEMPTION\] appId=com\.guidexos\.schedulerpreemptionpilot "
            r"result=(PASS|FAIL).*?timerDrivenSwitches=0x([0-9A-Fa-f]+).*?"
            r"applicationResumptions=0x([0-9A-Fa-f]+).*?"
            r"trustedDispatchesDuringWork=0x([0-9A-Fa-f]+).*?"
            r"desktopPumpsDuringWork=0x([0-9A-Fa-f]+).*?"
            r"desktopInputCallbacksDuringWork=0x([0-9A-Fa-f]+).*?"
            r"voluntaryYieldsDuringWork=0x([0-9A-Fa-f]+)", serial_text)
        mouse_during = [m.group(0) for m in MOUSE.finditer(serial_text)
                        if begin_at >= 0 and end_at >= 0 and begin_at < m.start() < end_at]
        key_dispatch_during = [m.group(0) for m in KEY.finditer(serial_text)
                               if begin_at >= 0 and end_at >= 0 and begin_at < m.start() < end_at]
        control_match = next((m for m in request_records
                              if begin_at >= 0 and end_at >= 0 and
                              begin_at < m.start() < end_at and int(m.group(3), 16) == 0), None)
        identity_match = bool(control_match and received_records and
                              int(control_match.group(1), 16) == int(received_records[0].group(1), 16) and
                              int(control_match.group(2), 16) == int(received_records[0].group(2), 16))
        cleanup = ("schedulerState=Completed" in serial_text and
                   "stackReleased=yes" in serial_text and
                   "resourcesReleased=yes schedulerStackReaped=yes" in serial_text)
        qac_log_text = (run / "qac-run.log").read_text(encoding="utf-8", errors="replace")
        release_ok = bool(row and release_record.get("id") == row["id"] and
                          release_record.get("state") == "Released" and
                          release_record.get("processId") == row["childPid"] and
                          release_record.get("degraded") is False and
                          after["eligible"])
        observations = {
            "timerDrivenSwitching": bool(preemption and preemption.group(1) == "PASS" and
                int(preemption.group(2), 16) >= 3 and
                preemption.group(2) == preemption.group(3) and
                int(preemption.group(7), 16) == 0),
            "trustedServiceAndDesktopPumpProgress": bool(preemption and
                int(preemption.group(4), 16) > 0 and int(preemption.group(5), 16) > 0),
            "mouseDesktopDispatchDuringMeasuredInterval": bool(mouse_during),
            "keyboardDesktopDispatchDuringMeasuredInterval": bool(key_dispatch_during),
            "recoveryUiControlActivatedDuringMeasuredInterval": bool(control_match),
            "requestCreatedBeforeMeasuredEnd": bool(control_match),
            "requestDeliveredAtRecoveryPoll": bool(received_records),
            "requestRuntimeGenerationMatches": identity_match,
            "acknowledgementPrecededRecoveryProgress": bool(accepted_at >= 0 and confirmed_at > accepted_at),
            "recoveryProgressObserved": confirmed_at >= 0,
            "fixtureReturnedNormally": "[SECURITY3H3] fixture returned PASS" in serial_text,
            "schedulerAndResourcesCleaned": cleanup,
            "keyboardDispatchedOnlyAfterInterval": bool(KEY.search(serial_text) and
                begin_at >= 0 and end_at >= 0 and KEY.search(serial_text).start() > end_at),
            "qacReleasedCleanly": release_ok,
            "positivePreemptionResult": bool(preemption and preemption.group(1) == "PASS"),
            "inputRequestTimingQualified": bool(control_match and request_during and not request_after),
        }
        duration_ticks = None
        tick_match = re.search(r"\[NATIVE-ELF-PREEMPTION-DIAG\] deltas pitTicks=0x([0-9A-Fa-f]+)", serial_text)
        if tick_match:
            duration_ticks = int(tick_match.group(1), 16)
        combined_core = all(observations[key] for key in (
            "timerDrivenSwitching", "trustedServiceAndDesktopPumpProgress",
            "mouseDesktopDispatchDuringMeasuredInterval",
            "recoveryUiControlActivatedDuringMeasuredInterval",
            "requestDeliveredAtRecoveryPoll", "requestRuntimeGenerationMatches",
            "acknowledgementPrecededRecoveryProgress", "recoveryProgressObserved",
            "fixtureReturnedNormally", "schedulerAndResourcesCleaned",
            "qacReleasedCleanly", "inputRequestTimingQualified"))
        keyboard_architecture_blocked = (
            combined_core and not observations["keyboardDesktopDispatchDuringMeasuredInterval"] and
            observations["keyboardDispatchedOnlyAfterInterval"])
        complete_run = not error and quit_sent and qac_process.returncode == 0
        result = {
            "status": "PASS" if all(observations.values()) and complete_run else
                ("ARCHITECTURAL_BLOCKED" if label == "combined" and
                 keyboard_architecture_blocked and complete_run else "PARTIAL"),
            "label": label, "observations": observations,
            "measuredPitTicks": duration_ticks,
            "measuredMillisecondsAt100Hz": duration_ticks * 10 if duration_ticks is not None else None,
            "mouseDispatchCountDuringInterval": len(mouse_during),
            "nativeApplicationMouseCallbacksDuringInterval":
                int(preemption.group(6), 16) if preemption else None,
            "keyboardDispatchCountDuringInterval": len(key_dispatch_during),
            "requestCreatedDuringInterval": bool(control_match),
            "requestCreatedAfterInterval": request_after,
            "reservation": row, "reservationFinal": release,
            "transientQacWarningObserved": "is degraded" in qac_log_text.lower(),
            "qacExit": qac_process.returncode, "quitSent": quit_sent,
            "finalPreflight": after, "error": error,
            "candidateManifestSha256": sha(manifest_path),
            "serialSha256": sha(serial) if serial.exists() else None,
            "runVarsInitialSha256": initial_vars_hash,
            "runVarsFinalSha256": sha(run / "vars.fd") if (run / "vars.fd").exists() else None}
        save("result.json", result)
        print(json.dumps({"run": str(run), "result": result}, default=str))
        return result

    if len(sys.argv) == 3 and sys.argv[1] == "--combined-only":
        measured_ms = int(sys.argv[2], 10)
        first = {"measuredMillisecondsAt100Hz": measured_ms}
    else:
        first = run_once("timing", request_offset_ms=None)
        if first.get("deferred"):
            print("SECURITY3H3R1_QAC_DEFERRED")
            return 20
        measured_ms = first.get("measuredMillisecondsAt100Hz")
    if not measured_ms or measured_ms < 10000:
        print("SECURITY3H3R1_PARTIAL: calibration did not establish a usable measured interval")
        return 1
    second = run_once("combined", request_offset_ms=max(0, measured_ms - 3000))
    if second.get("deferred"):
        print("SECURITY3H3R1_QAC_DEFERRED")
        return 20
    accepted = all(second.get("observations", {}).get(key, False) for key in (
        "timerDrivenSwitching", "trustedServiceAndDesktopPumpProgress",
        "mouseDesktopDispatchDuringMeasuredInterval",
        "keyboardDesktopDispatchDuringMeasuredInterval",
        "recoveryUiControlActivatedDuringMeasuredInterval",
        "requestDeliveredAtRecoveryPoll", "requestRuntimeGenerationMatches",
        "acknowledgementPrecededRecoveryProgress", "recoveryProgressObserved",
        "fixtureReturnedNormally", "schedulerAndResourcesCleaned", "qacReleasedCleanly",
        "inputRequestTimingQualified"))
    observations = second.get("observations", {})
    core_keys = (
        "timerDrivenSwitching", "trustedServiceAndDesktopPumpProgress",
        "mouseDesktopDispatchDuringMeasuredInterval",
        "recoveryUiControlActivatedDuringMeasuredInterval",
        "requestDeliveredAtRecoveryPoll", "requestRuntimeGenerationMatches",
        "acknowledgementPrecededRecoveryProgress", "recoveryProgressObserved",
        "fixtureReturnedNormally", "schedulerAndResourcesCleaned", "qacReleasedCleanly",
        "inputRequestTimingQualified")
    blocked = (all(observations.get(key, False) for key in core_keys) and
               not observations.get("keyboardDesktopDispatchDuringMeasuredInterval", False) and
               observations.get("keyboardDispatchedOnlyAfterInterval", False))
    outcome = ("SECURITY3H3R1_NONYIELDING_RECOVERY_ACCEPTED" if accepted else
               "SECURITY3H3R1_ARCHITECTURAL_BLOCKED" if blocked else
               "SECURITY3H3R1_PARTIAL")
    print(outcome)
    return 0 if accepted or blocked else 1


if __name__ == "__main__":
    sys.exit(main())
