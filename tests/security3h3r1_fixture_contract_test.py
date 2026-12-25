#!/usr/bin/env python3
"""Deterministic contract checks for the isolated SECURITY3H3R1 fixture."""
import json
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]


def require(condition, message):
    if not condition:
        raise SystemExit("FAIL: " + message)
    print("PASS: " + message)


def main():
    fixture = ROOT / "sdk/samples/security3h3r1recoverypilot"
    manifest = json.loads((fixture / "app.json").read_text(encoding="utf-8"))
    ordinary = json.loads((ROOT / "sdk/samples/recoveryuifixture/app.json").read_text(encoding="utf-8"))
    source = (fixture / "main.cpp").read_text(encoding="utf-8")
    cmake = (fixture / "CMakeLists.txt").read_text(encoding="utf-8")
    loader = (ROOT / "kernel/core/native_elf_baremetal.cpp").read_text(encoding="utf-8")
    boot = (ROOT / "kernel/core/main.cpp").read_text(encoding="utf-8")
    desktop = (ROOT / "kernel/core/desktop.cpp").read_text(encoding="utf-8")
    pump = loader.split("static void pump_desktop(Runtime* runtime)", 1)[1].split(
        "static uint64_t counter_delta", 1)[0]
    desktop_loop = desktop.split("void cooperative_yield()", 1)[1].split(
        "void shutdown()", 1)[0]

    require(manifest["id"] == "com.guidexos.schedulerpreemptionpilot" and
            manifest["entries"][0]["executionModel"] == "timer-preemption-pilot-v1",
            "fixture uses the already-qualified explicit pilot identity")
    require(ordinary["id"] != manifest["id"] and
            ordinary["entries"][0]["executionModel"] == "cooperative-scheduler-v1",
            "ordinary recovery fixture remains outside timer-pilot eligibility")
    require('text_equal(package->id, "com.guidexos.schedulerpreemptionpilot")' in loader and
            'text_equal(executionModel, "timer-preemption-pilot-v1")' in loader,
            "loader accepts timer-pilot execution only for its canonical diagnostic identity")
    require('setCurrentPreemptionEligible(true)' in loader and
            'if (runtime && runtime->preemptionPilot &&' in loader,
            "timer eligibility is enabled through the existing pilot host-log gate")
    require("SECURITY3H3R1_PILOT_PASSES 64" in cmake and
            "SECURITY3H3R1_RFLAGS_ITERATIONS 200000000" in cmake and
            "static_assert(SECURITY3G_PILOT_PASSES == 64" in source and
            "static_assert(SECURITY3G_RFLAGS_PROBE_ITERATIONS == kRflagsIterations" in source,
            "guest workload counts have fixed compile-time limits")
    require('"workload"' not in manifest and '"iterations"' not in manifest and
            "get_ticks_ms" not in source.split(
                'host->log(context, "SECURITY3G-NONYIELD-BEGIN")', 1)[1].split(
                'host->log(context, "SECURITY3G-NONYIELD-END")', 1)[0],
            "manifest and measured region expose no guest-work parameters or host calls")
    require("kAckWaitIterationLimit = 64u" in source and
            "kAckProgressDelayMs = 500u" in source and
            "host->poll_event(context, &event" in source and
            source.index("host->recovery_ack(context") <
            source.index("await_progress_delay(host, context)") <
            source.rindex("host->present_frame(context, window"),
            "acknowledgement waits through bounded cooperative polling before a later progress frame")
    require(boot.count('launch("com.guidexos.schedulerpreemptionpilot")') == 1 and
            'GXOS_SECURITY3H3R1_RECOVERY_DIAGNOSTIC' in boot,
            "only the isolated R1 build auto-launches the combined fixture")
    require("desktop key dispatch" in desktop and "desktop mouse dispatch" in desktop and
            "GXOS_SECURITY3H3R1_RECOVERY_DIAGNOSTIC" in desktop,
            "input evidence is diagnostic-only and records both desktop dispatch paths")
    require("desktop::handle_mouse" in pump and "input::poll()" in pump and
            "ps2keyboard::has_key" not in pump and
            "ps2keyboard::has_key()" in desktop_loop and
            "handle_key_with_modifiers(key, modifiers)" in desktop_loop,
            "timer-driven root pump dispatches mouse while keyboard waits for cooperative desktop loop")
    print("SECURITY3H3R1_FIXTURE_CONTRACT_PASS")


if __name__ == "__main__":
    main()
