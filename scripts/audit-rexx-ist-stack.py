#!/usr/bin/env python3
"""Account for RECOVERY8R5 AMD64 IST landing, work and nested terminal paths."""

import argparse
from dataclasses import replace
from hashlib import sha256
import json
from pathlib import Path
import re
import subprocess

from rexx_ist_model import audit_entry

from rexx_stack_reports import (
    Frame, disassemble, reachable_frames, read_reports, read_unwind, symbol,
    text_digest, verify_machine_edges, verify_prologue, weigh_paths,
)


KERNEL = Path(__file__).resolve().parents[1] / "kernel"
INTERRUPTS = "core/interrupts.o"
SCHEDULER_ASM = "arch/protected_task.o"
EXCEPTION = "gxos_native_exception_dispatch"
IRQ = "irq_dispatch"
SCHEDULER_SWITCH = "gxos_amd64_call_s22r30_scheduler_stack"
TIMER_HANDLER = "_ZN6kernel14protected_task18handle_s22r30_irq0EPKNS_22amd64_timer_preemption16InterruptContextE"
QUERY_FRAME = "_ZN6kernel6memory11query_frameEyPNS0_9FrameInfoE"
REGISTER_IRQ = "_ZN6kernel10interrupts12register_irqEhPFvvE"
INIT_FRAME_OWNER = "_ZN6kernel6memory22initialize_frame_ownerERKNS0_16FrameOwnerConfigE"
OBJECTS = (
    INTERRUPTS, "core/native_elf_baremetal.o", "core/protected_task.o",
    "core/file_clipboard.o", "core/physical_frame_owner.o",
    "core/amd64_memory_foundation.o", "arch/arch.o", "rexx/rexx_private_stack.o",
    "core/pit.o", "core/ps2keyboard.o", "core/ps2mouse.o", "core/mouse_input_trace.o",
    "core/nic.o", "core/system_service_bridge.o",
)
MAIN_IRQ_TARGETS = (
    "_ZN6kernel3pit11irq_handlerEv",
    "_ZN6kernel11ps2keyboard11irq_handlerEv",
    "_ZN6kernel8ps2mouse11irq_handlerEv",
    "_ZN6kernel3nic11irq_handlerEv",
)
IST_BASES = {
    1: "gxos_exception_stack",
    2: "gxos_s22r30_irq_stack",
    3: "gxos_rexx_general_exception_entry_stack",
    4: "gxos_rexx_page_fault_emergency_stack",
    5: "gxos_rexx_double_fault_emergency_stack",
    6: "gxos_rexx_nmi_emergency_stack",
    7: "gxos_rexx_machine_check_emergency_stack",
}
ERROR_VECTORS = {8, 10, 11, 12, 13, 14, 17, 21, 29, 30}
EDGE_RECORD = re.compile(r'sourcename: "([^"]+)" targetname: "([^"]+)" label: "([^"]*)"')
EXCEPTION_GPRS = tuple("r15 r14 r13 r12 r11 r10 r9 r8 rdi rsi rbp rbx rdx rcx rax".split())
ORDINARY_IRQ_GPRS = tuple("rax rcx rdx rsi rdi r8 r9 r10 r11".split())
TIMER_IRQ_GPRS = tuple("rax rcx rdx rbx rbp rsi rdi r8 r9 r10 r11 r12 r13 r14 r15".split())
SCHEDULER_GPRS = tuple("rbp rbx rsi rdi r12 r13 r14 r15".split())
WORD = 8
HARDWARE_FRAME = 5 * WORD
WIN64_HOME = 32
IST_CAPACITY = 16 * 1024
ALIGN_RSP = "and rsp,0xfffffffffffffff0"

# These sources establish the topology, non-stack data references and the
# callback identities that an optimized GCC graph cannot express.
REVIEWED_SOURCES = {
    "core/interrupts.cpp": "1e6991b58659e861538a7e259dd2ad50233016f0fd2c7f05f98e1acf370e825e",
    "core/main.cpp": "1890272eaa94c51fec4162bf3b9f06c0675463068205429302e60eefa003b266",
    "core/system_service_bridge.cpp": "d54b37b537f91160f4306e4d4c6aa138e62cfeb293a4cb258e0b1a292daad1be",
    "core/physical_frame_owner.cpp": "4928305135c2258a7496d27b81019ccfcc29f7d5c6adbaf38075ec48dc91c5ef",
    "core/amd64_memory_foundation.cpp": "cf64fa0a67cf9f2d35bb603c0599fcb1d0a932cab4fb8176b4c93f71a38ab1ea",
    "core/native_elf_baremetal.cpp": "e75201c47dce9a41becdbc25746e9f7e9566102063a3d703eff7988ac6586cd3",
    "core/protected_task.cpp": "64561f9df2b34f49df4f9c66bc58ae6b1ba2ab0d8df2e3b2fb4ca9f5b22c87e7",
    "core/include/kernel/amd64_recovery7_exception_entry.h": "71891472e01a4c03c94067d5e1de7cfffcbe917709ccfbc47fa267c0e3aeaa11",
    "arch/amd64/protected_task.asm": "0d724d8dec33f5afe5cd57be2e4a0842693397b3df803c4de6249ece354062ea",
    "arch/amd64/native_elf_call.asm": "7ae26287d8bf9bbf1060038ff61686566a2757926cc479c90a769d246e4a5f0e",
}


def require(condition, message):
    if not condition:
        raise ValueError(message)


def instructions(block):
    return [
        re.sub(r"\s+", " ", line.split("#", 1)[0].split("\t", 1)[0].strip())
        for line in re.findall(r"^[ \t]*[\da-f]+:[ \t]+(.+)$", block.code, flags=re.M)
    ]


def nm_addresses(nm, file):
    listing = subprocess.check_output([nm, "--defined-only", str(file)], encoding="utf-8")
    return {name: int(addr, 16) for addr, name in
            re.findall(r"^([\da-f]+) [tTbBdDrR] (\S+)$", listing, flags=re.M)}


def scheduler_switch(blocks):
    expected = [f"push {r}" for r in SCHEDULER_GPRS]
    expected += ["mov r15,rsp", "mov r12,rcx", "mov r13,rdx", "mov r14,r8",
                 "mov rsp,r14", ALIGN_RSP, "sub rsp,0x20", "mov rcx,r13",
                 "call r12", "mov rsp,r15"]
    expected += [f"pop {r}" for r in reversed(SCHEDULER_GPRS)] + ["ret"]
    require(instructions(blocks[SCHEDULER_SWITCH])[:len(expected)] == expected,
            "Unexpected S22R30 scheduler switch")
    return (len(SCHEDULER_GPRS) + 1) * WORD, WIN64_HOME + WORD


def read_linked_graph(object_dir, map_path, image_symbols):
    map_code = map_path.read_text(encoding="utf-8").split("Linker script and memory map", 1)[1]
    owners = {
        name: obj
        for name, addr, obj in re.findall(
            r"^ \.text\$(\S+)\s+(0x[\da-f]+)[ \t]+0x[\da-f]+[ \t]+[^\n]*/obj/(\S+\.o)$",
            map_code, flags=re.M)
        if image_symbols.get(name) == int(addr, 16)
    }
    # Header-inline serial routines are COMDAT. Use the prevailing object's
    # report, including when it comes from a unit outside the IRQ call path.
    objects = sorted(set(OBJECTS) | {obj for name, obj in owners.items() if "kernel6serial" in name})
    definitions, edges = {}, {}
    for obj in objects:
        local_defs, local_edges = read_reports(object_dir, [obj])
        for node, frame in local_defs.items():
            if node in owners and owners[node] != obj:
                continue
            require(node not in definitions, f"Ambiguous linked frame for {node}")
            definitions[node] = frame
            edges[node] = local_edges[node]
    return definitions, edges, owners, objects


def find_node(definitions, fragment):
    node, = [n for n in definitions if fragment in symbol(n)]
    return node


def check_registered_writers(object_dir, map_path, nm):
    map_code = map_path.read_text(encoding="utf-8")
    objects = sorted(set(re.findall(r"^LOAD [^\n]*/obj/(\S+\.o)$", map_code, flags=re.M)))
    require(INTERRUPTS in objects, "No linked interrupt object in map")
    registrations = {REGISTER_IRQ: set(), INIT_FRAME_OWNER: set()}
    importers = {setter: set() for setter in registrations}
    for start in range(0, len(objects), 64):
        result = subprocess.check_output([nm, "-A", "-P", "-u", *objects[start:start + 64]],
                                         cwd=object_dir, encoding="utf-8")
        for obj, name in re.findall(r"^(\S+\.o): (\S+) U\b", result, flags=re.M):
            if name in importers:
                importers[name].add(obj)
    require(importers == {REGISTER_IRQ: {"core/main.o", "core/system_service_bridge.o"},
                          INIT_FRAME_OWNER: {"core/amd64_memory_foundation.o"}},
            "Unexpected compiled imports of IRQ or frame-owner registration")
    for obj in sorted(set.union(*importers.values())):
        graph = (object_dir / obj).with_suffix(".ci")
        text = graph.read_text(encoding="utf-8", errors="replace")
        for caller, callee, site in EDGE_RECORD.findall(text):
            if callee in registrations:
                registrations[callee].add((caller, site))
    expected_irq = {("kernel_main", f"core/main.cpp:{n}") for n in
                    ("1348:41", "1560:45", "1657:41", "1663:41")}
    expected_irq.add(("_ZN6kernel21system_service_bridge4initEv", "core/system_service_bridge.cpp:299:29"))
    require(registrations[REGISTER_IRQ] == expected_irq, "Unreviewed IRQ registrations")
    require(registrations[INIT_FRAME_OWNER] == {
        ("_ZN6kernel6memory28initialize_amd64_task_memoryEPKN8guideXOS8BootInfoE",
         "core/amd64_memory_foundation.cpp:315:54")
    }, "Unreviewed frame-owner configuration")
    return {setter: {"linked_importers": sorted(importers[setter]), "sites": sorted(sites)}
            for setter, sites in registrations.items()}


def check_indirect_sites(object_dir, machine, object_symbols):
    for obj, caller, locations in (
        (INTERRUPTS, IRQ, {"core/interrupts.cpp:544:31"}),
        ("core/physical_frame_owner.o", QUERY_FRAME,
         {"core/physical_frame_owner.cpp:42:54", "core/physical_frame_owner.cpp:48:47"}),
    ):
        text = (object_dir / obj).with_suffix(".ci").read_text(encoding="utf-8")
        reported = {site for node, callee, site in EDGE_RECORD.findall(text)
                    if node == caller and callee == "__indirect_call"}
        require(reported == locations, f"Unreviewed indirect sites in {caller}")
    dispatch = machine[INTERRUPTS][IRQ].code
    table = object_symbols["_ZN6kernel10interruptsL10s_handlersE"]
    require(re.search(rf"(?:lea|mov)\s+[^\n]+\[rip\+{table:#x}\][^\n]*\.bss", dispatch),
            "IRQ dispatcher table address changed")
    query = machine["core/physical_frame_owner.o"][QUERY_FRAME]
    require([i for i in instructions(query) if i.startswith("call ")] ==
            ["call rax", "call QWORD PTR [rip+0x28]"] and
            re.search(r"mov\s+rax,QWORD PTR \[rip\+0x20\][^\n]*\.bss", query.code),
            "Frame-owner callback slots changed")
    return {QUERY_FRAME: {("call", "QWORD PTR [rip+0x28]", ".bss")}}


def audit(object_dir, map_path, image, profile, objdump, nm):
    for name, digest in REVIEWED_SOURCES.items():
        require(text_digest(KERNEL / name) == digest, f"Review changed topology source {name}")
    image_symbols = nm_addresses(nm, image)
    timer = profile == "timer"
    require(("gxos_s22r30_irq_stack" in image_symbols) == timer and
            ("gxos_recovery8_expected_interrupted_rsp" in image_symbols) == (profile == "pf"),
            "Wrong kernel image for the requested profile")
    definitions, edges, owners, objects = read_linked_graph(object_dir, map_path, image_symbols)
    machine = {name: disassemble(objdump, object_dir / name) for name in objects}
    unwind = {name: read_unwind(objdump, object_dir / name) for name in objects}
    interrupt_stubs = machine[INTERRUPTS]
    object_symbols = nm_addresses(nm, object_dir / INTERRUPTS)
    entry = audit_entry(object_dir / "arch/rexx_ist_entry.o", timer, objdump, nm, image, image_symbols)
    exception_bytes = entry["frame_bytes"]
    require(exception_bytes == 176, "Exception frame size differs from the normalized contract")
    work_entry = exception_bytes + WIN64_HOME + WORD
    stack_bases = {f"IST{n}": image_symbols[name] for n, name in IST_BASES.items() if n != 2 or timer}
    baselines = {name: {"base": f"{addr:#x}", "capacity_bytes": IST_CAPACITY}
                 for name, addr in stack_bases.items()}

    # Close the two kinds of function-pointer calls from the boot-time
    # registrations and the sole owner configuration for this kernel.
    registered = check_registered_writers(object_dir, map_path, nm)
    memory_slots = check_indirect_sites(object_dir, machine, object_symbols)
    com2 = find_node(definitions, "L16serialIrqHandlerEv")
    critical_enter = find_node(definitions, "L29enter_memory_critical_sectionEPv")
    critical_leave = find_node(definitions, "L29leave_memory_critical_sectionEPvy")
    main_machine = disassemble(objdump, object_dir / "core/main.o")["kernel_main"].code
    for handler in MAIN_IRQ_TARGETS:
        require(f".refptr.{handler}" in main_machine, f"Missing linked IRQ target {handler}")
    machine_init = machine["core/system_service_bridge.o"]["_ZN6kernel21system_service_bridge4initEv"].code
    require(f"<{symbol(com2)}>" in machine_init, "COM2 registration target changed")
    configure = machine["core/amd64_memory_foundation.o"][
        "_ZN6kernel6memory28initialize_amd64_task_memoryEPKN8guideXOS8BootInfoE"].code
    require(all(f"<{symbol(n)}>" in configure for n in (critical_enter, critical_leave)),
            "Missing AMD64 frame-owner callback addresses")
    irq_targets = [*MAIN_IRQ_TARGETS, com2]
    for caller, targets in ((IRQ, irq_targets), (QUERY_FRAME, (critical_enter, critical_leave))):
        require("__indirect_call" in edges[caller], f"Missing reviewed indirect site at {caller}")
        edges[caller].remove("__indirect_call")
        edges[caller].update(targets)

    starts = [EXCEPTION, IRQ, *irq_targets, QUERY_FRAME]
    extra_addresses = {}
    scheduler_root, scheduler_entry = None, 0
    if timer:
        switch_old, scheduler_entry = scheduler_switch(disassemble(objdump, object_dir / SCHEDULER_ASM))
        definitions[SCHEDULER_SWITCH] = Frame("AMD64 NASM switch, originating stack",
                                             switch_old, "static", SCHEDULER_ASM)
        scheduler_root = find_node(definitions, "L21s22r30_scheduler_stepEPv")
        starts.append(scheduler_root)
        caller = machine["core/protected_task.o"][TIMER_HANDLER].code
        require(re.search(rf"lea\s+rcx,\[rip[^\]]*\][^\n]*<{symbol(scheduler_root)}>\n"
                          rf"[^\n]*call[^\n]*\.refptr\.{SCHEDULER_SWITCH}\b", caller),
                "Scheduler callback does not match the fixed off-IST target")
        extra_addresses[TIMER_HANDLER] = {symbol(scheduler_root), "gxos_s22r30_scheduler_stack_bottom",
                                          "gxos_s22r30_scheduler_stack_top"}
        top = image_symbols["gxos_s22r30_scheduler_stack_top"]
        stack_bases["scheduler"] = image_symbols["gxos_s22r30_scheduler_stack_bottom"]
        require(top - stack_bases["scheduler"] == IST_CAPACITY, "Scheduler stack size changed")
        baselines["scheduler"] = {"base": f"{stack_bases['scheduler']:#x}", "capacity_bytes": IST_CAPACITY}

    ranges = sorted(stack_bases.values())
    require(all(a % 16 == 0 for a in ranges) and
            all(b - a >= IST_CAPACITY for a, b in zip(ranges, ranges[1:])),
            "Misaligned or overlapping linked stack storage")

    extra_addresses["gxos_amd64_record_user_fault"] = {
        "gxos_amd64_user_kernel_resume", "gxos_task_lifecycle_stack_bottom",
        "gxos_task_lifecycle_stack_top", "gxos_protected_task_kernel_resume_rsp",
        "gxos_protected_task_kernel_resume_rip", "gxos_protected_task_kernel_resume_rflags",
        "gxos_protected_task_kernel_fs_base", "gxos_protected_task_kernel_gs_base",
    }
    extra_addresses[EXCEPTION] = {"gxos_native_call_on_stack", "gxos_native_call_on_stack_end"}
    if profile == "pf":
        extra_addresses[EXCEPTION].update({"gxos_rexx_page_fault_emergency_stack",
                                           "gxos_recovery8_expected_interrupted_rsp"})
    reached = reachable_frames(starts, definitions, edges)
    compiled = reached - {SCHEDULER_SWITCH}
    prologues = {}
    linked_unwind = read_unwind(objdump, image)
    for node in sorted(compiled):
        frame = definitions[node]
        code = machine[frame.object_name][symbol(node)]
        records = unwind[frame.object_name]
        if node in owners:
            # A COMDAT's relocatable section also starts at zero. Its
            # selected unwind record has a unique address in the linked PE.
            code = replace(code, start=image_symbols[node])
            records = linked_unwind
        prologues[node] = verify_prologue(frame, code, records,
                                          transient_flags_push=node == critical_enter)
    machine_checks = verify_machine_edges(definitions, edges, compiled, machine, extra_addresses,
                                           memory_slots)
    # PUSHF; POP in the frame-owner entry's inline assembly is live for one
    # word beyond its GCC-reported frame. It is not a Win64 prologue save.
    weights = dict(definitions)
    weights[critical_enter] = replace(weights[critical_enter],
                                      byte_count=weights[critical_enter].byte_count + WORD)
    totals, _ = weigh_paths(weights, edges, {}, (), starts)
    ordinary = totals[IRQ]
    if timer:
        # Only IRQ0 can enter the S22R30 handler. Other IRQs use IST1,
        # regardless of the conservatively admitted handler candidates.
        require(TIMER_HANDLER in edges[IRQ], "Missing S22R30 dispatch edge")
        other_irq_edges = {**edges, IRQ: edges[IRQ] - {TIMER_HANDLER}}
        ordinary = weigh_paths(weights, other_irq_edges, {}, (), [IRQ])[0][IRQ]

    def budget(stack, path, size):
        require(size < IST_CAPACITY, f"{stack} exceeds its offline capacity at {path}")
        baselines[stack].setdefault("paths", {})[path] = size

    landing = entry["landing_bytes"]
    budget("IST1", "exception_dispatch_work", landing + work_entry + totals[EXCEPTION]["bytes"])
    budget("IST1", "irq_nonzero_work" if timer else "irq_work", landing + work_entry + ordinary["bytes"])
    if timer:
        budget("IST2", "irq0_including_pre_switch_work", landing + work_entry + totals[IRQ]["bytes"])
        switch_path = {**edges, IRQ: {TIMER_HANDLER}, TIMER_HANDLER: {SCHEDULER_SWITCH}}
        switch_peak = weigh_paths(weights, switch_path, {}, (), [IRQ])[0][IRQ]["bytes"]
        budget("IST2", "irq0_at_scheduler_switch", landing + work_entry + switch_peak)
        budget("scheduler", "s22r30_continuation", scheduler_entry + totals[symbol(scheduler_root)]["bytes"])
    for n in range(3, 8):
        budget(f"IST{n}", "disposable_landing_and_terminal", landing)
    for item in baselines.values():
        item["upper_bound_bytes"] = max(item["paths"].values())
        item["headroom_bytes"] = IST_CAPACITY - item["upper_bound_bytes"]

    files = [Path(name).with_suffix(ext) for name in [*objects, "core/main.o"]
             for ext in (".o", ".ci", ".su")]
    files.append(Path("arch/rexx_ist_entry.o"))
    if timer:
        files.append(Path(SCHEDULER_ASM))
    extra_assembly = ({
        "old_stack_before_scheduler_switch_bytes": definitions[SCHEDULER_SWITCH].byte_count,
        "new_stack_scheduler_entry_bytes": scheduler_entry,
    } if timer else {})
    return {
        "profile": profile,
        "status": "PASS_OFFLINE_NESTING_MODEL",
        "entry_and_nesting": entry,
        "stacks": baselines,
        "hardware_frame_bytes": HARDWARE_FRAME,
        "work_frame_and_win64_call_bytes": work_entry,
        "reserved_landing_bytes": landing,
        "exception_dispatch_abi_bytes": WIN64_HOME + WORD,
        "exception_entry_normalized_bytes": exception_bytes,
        "protected_resume_flags_push_off_ist_bytes": WORD,
        "extra_return_allowance_per_graph_frame_bytes": WORD,
        "transient_flags_pushes": {symbol(critical_enter): WORD},
        "additional_assembly": extra_assembly,
        "checked_irq_stubs": 16,
        "checked_exception_stubs": 32,
        "exception_entry_vectors": {
            "IST3": [n for n in range(32) if n not in (2, 8, 14, 18)],
            "IST4": [14], "IST5": [8], "IST6": [2], "IST7": [18],
        },
        "verified_compiled_frames": len(compiled),
        "resolved_targets": {
            IRQ: [symbol(n) for n in irq_targets],
            QUERY_FRAME: [symbol(critical_enter), symbol(critical_leave)],
            **({SCHEDULER_SWITCH: [symbol(scheduler_root)]} if timer else {}),
        },
        "registration_sites": registered,
        "linked_comdat_winners": {n: owners[n] for n in sorted(compiled) if n in owners},
        "ist1_irq_graph": ordinary,
        "graph_peaks": totals,
        "frames": {
            symbol(node): {
                "reported_bytes": definitions[node].byte_count,
                "machine_prologue_bytes": prologues.get(node),
                "object": definitions[node].object_name,
                "same_stack_callees": sorted(symbol(child) for child in edges.get(node, ())),
            } for node in sorted(reached, key=symbol)
        },
        "machine_reference_checks": machine_checks,
        "reviewed_source_sha256_lf": REVIEWED_SOURCES,
        "inputs_sha256": {f.as_posix(): sha256((object_dir / f).read_bytes()).hexdigest()
                          for f in sorted(set(files))},
        "kernel_pe_sha256": sha256(image.read_bytes()).hexdigest(),
        "link_map_sha256": sha256(map_path.read_bytes()).hexdigest(),
    }


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--object-dir", type=Path, required=True)
    parser.add_argument("--link-map", type=Path, required=True)
    parser.add_argument("--image", type=Path, required=True)
    parser.add_argument("--profile", choices=("optin", "timer", "pf"), required=True)
    parser.add_argument("--output", type=Path, required=True)
    parser.add_argument("--objdump", default="objdump")
    parser.add_argument("--nm", default="nm")
    args = parser.parse_args()
    try:
        report = audit(args.object_dir, args.link_map, args.image, args.profile, args.objdump, args.nm)
    except (IndexError, KeyError, OSError, ValueError, subprocess.CalledProcessError) as exc:
        parser.exit(1, f"REXX IST audit failed: {exc}\n")
    args.output.write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8")
    for name, budget in report["stacks"].items():
        print(f"{args.profile} {name}: {budget['upper_bound_bytes']:,} of {IST_CAPACITY:,} bytes")


if __name__ == "__main__":
    main()
