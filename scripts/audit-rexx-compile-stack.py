#!/usr/bin/env python3
"""Bound the callback-free AMD64 REXX compile continuation from GCC reports."""

import argparse
from hashlib import sha256
import json
from pathlib import Path
import re
import subprocess

from rexx_stack_reports import (
    WIN64_RETURN_BYTES, disassemble, reachable_frames, read_reports, read_unwind,
    symbol, text_digest, verify_machine_edges, verify_prologue, weigh_paths,
)


REPO = Path(__file__).resolve().parents[1]
OBJECTS = (
    "rexx-audit/rexx_private_stack.o",
    "rexx/rexx_lexer.o",
    "rexx/rexx_parser.o",
    "rexx/rexx_compiler.o",
    "rexx/rexx_alloc.o",
    "core/cxx_runtime.o",
)
SWITCH = "arch/rexx_private_stack.o"
SWITCH_SYMBOL = "gxos_amd64_rexx_call_on_private_stack"
STAGES = (
    "rexx_lexer_init",
    "rexx_parser_parse_owned",
    "rexx_compiler_compile_owned",
    "rexx_parser_dispose_owned",
)
REJECTION_ENTRIES = (
    "rexx_parser_init", "rexx_parser_parse", "rexx_compiler_compile",
    "rexx_parser_free_ast", "rexx_bytecode_chunk_free",
)
# These source reviews establish which activations charge each counter and
# the fixed assembly call target. A source change requires reviewing the model.
REVIEWED_SOURCES = {
    "rexx_parser.c": "cc368301d148eb28679aac8d852fb7080a778150255ecccc76cf6644e4002fd6",
    "rexx_compiler.c": "3a26d01ae9e5aa356da33c14ed860675d046159298fa293c5baa24119c2852c8",
    "kernel/shell/rexx_private_stack.cpp": "35fe2782bee950d283aba9c692d224a846ebbf9fa0247d6d08a58800f9f8b57a",
    "kernel/arch/amd64/rexx_private_stack.asm": "926d0d310933c46a5e8fbd82cbd8eaffb58ececa61a79eeda3c09038f02b336f",
}
DEPTH_GROUPS = (
    ("rexx_parser_parse_clause", "rexx_parser_parse_expression_internal"),
    ("rexx_compiler_compile_clause_list",),
    ("rexx_compiler_compile_expression",),
)


def read_nesting_limit(file, name):
    header = (REPO / file).read_text(encoding="utf-8")
    match = re.search(rf"^#define {name} \(\(size_t\)(\d+)u\)$", header, re.M)
    if not match:
        raise ValueError(f"Cannot read the nesting limit {name} from {file}")
    return int(match[1])


def switch_bytes(machine, switched_root, launcher, blocks):
    instructions = [
        re.sub(r"\s+", " ", match.strip())
        for match in re.findall(r"^\s*[\da-f]+:\s+(.*)$", blocks[SWITCH_SYMBOL].code, flags=re.M)
    ]
    if instructions[6:] != [
        "push r12", "mov r12,rsp", "mov r10,rcx", "mov r11,rdx", "mov rax,r8",
        "mov rsp,r10", "sub rsp,0x20", "mov rcx,rax", "call r11",
        "mov rsp,r12", "pop r12", "ret",
    ]:
        raise ValueError("Stack switch no longer matches the reviewed Win64 sequence")
    launch_code = machine[OBJECTS[0]][symbol(launcher)].code
    bind = rf"\blea\s+rdx,\[rip[^\]]*\][^\n]*<{re.escape(symbol(switched_root))}>"
    call = rf"\bcall\s+[^\n]*\.refptr\.{SWITCH_SYMBOL}\b"
    if len(re.findall(call, launch_code)) != 1 or not re.search(bind + r"[^\n]*\n(?:[^\n]*\n)?[^\n]*" + call, launch_code):
        raise ValueError("Launcher does not bind the sole stack switch to invoke_compile")
    return 32 + WIN64_RETURN_BYTES


def audit(object_dir, objdump):
    for name, expected in REVIEWED_SOURCES.items():
        if text_digest(REPO / name) != expected:
            raise ValueError(f"Review the recursion or switch premise for changed source {name}")
    parser_limit = read_nesting_limit("rexx_parser.h", "REXX_PARSER_MAX_NESTING")
    compiler_limit = read_nesting_limit("rexx_compiler.h", "REXX_COMPILER_MAX_NESTING")
    limits = (parser_limit + 1, compiler_limit + 1, compiler_limit + 1)
    definitions, edges = read_reports(object_dir, OBJECTS)
    switched_root, = [n for n in definitions if symbol(n).endswith("L14invoke_compileEPv")]
    launcher, = [n for n in definitions if "L26rexx_qualification_compileE" in symbol(n)]
    if edges[switched_root] != set(STAGES) or SWITCH_SYMBOL not in edges[launcher]:
        raise ValueError("The compile-only root or switch has unexpected callees")
    starts = (switched_root, *STAGES, *REJECTION_ENTRIES)
    reached = reachable_frames(starts, definitions, edges)
    charging = {}
    for index, names in enumerate(DEPTH_GROUPS):
        for name in names:
            node, = [n for n in reached if symbol(n) == name]
            charging[node] = index
    machine = {name: disassemble(objdump, object_dir / name) for name in OBJECTS}
    unwind = {name: read_unwind(objdump, object_dir / name) for name in OBJECTS}
    prologues = {}
    for node in reached:
        frame = definitions[node]
        prologues[node] = verify_prologue(
            frame, machine[frame.object_name][symbol(node)], unwind[frame.object_name])
    machine_counts = verify_machine_edges(definitions, edges, reached, machine)
    switch = switch_bytes(machine, switched_root, launcher, disassemble(objdump, object_dir / SWITCH))
    totals, states = weigh_paths(definitions, edges, charging, limits, starts)
    stack_header = (REPO / "kernel/core/include/kernel/guarded_supervisor_stack.h").read_text(
        encoding="utf-8")
    capacity_match = re.search(r"kRexxGuardedStackUsableBytes = (\d+)u \* (\d+)u;", stack_header)
    if not capacity_match:
        raise ValueError("Cannot read the RECOVERY7 stack capacity")
    capacity = int(capacity_match[1]) * int(capacity_match[2])
    bound = totals[symbol(switched_root)]["bytes"] + switch
    if bound >= capacity:
        raise ValueError(f"Compile stack needs {bound} bytes for a {capacity}-byte mapping")
    files = [Path(n).with_suffix(s) for n in OBJECTS for s in (".o", ".ci", ".su")]
    files.append(Path(SWITCH))
    return {
        "status": "PASS_SYNCHRONOUS_COMPILE_ONLY",
        "normal_stack_capacity_bytes": capacity,
        "synchronous_upper_bound_bytes": bound,
        "remaining_capacity_bytes": capacity - bound,
        "switch_charge_bytes": switch,
        "verified_reachable_static_frames": len(reached),
        "additional_charge_per_reported_frame_bytes": WIN64_RETURN_BYTES,
        "maximum_activations_including_rejection": dict(zip(
            ("parser_shared", "compiler_clause", "compiler_expression"), limits
        )),
        "weighted_states": states,
        "machine_reference_checks": machine_counts,
        "roots": totals,
        "reachable_frames": {
            symbol(n): {
                "frame_bytes": definitions[n].byte_count,
                "machine_prologue_bytes": prologues[n],
                "object": definitions[n].object_name,
                "callees": sorted(symbol(target) for target in edges.get(n, ())),
            }
            for n in sorted(reached, key=symbol)
        },
        "reviewed_source_sha256_lf": REVIEWED_SOURCES,
        "inputs_sha256": {p.as_posix(): sha256((object_dir / p).read_bytes()).hexdigest() for p in files},
    }


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--object-dir", type=Path, required=True)
    parser.add_argument("--output", type=Path, required=True)
    parser.add_argument("--objdump", default="objdump")
    args = parser.parse_args()
    try:
        report = audit(args.object_dir, args.objdump)
    except (KeyError, OSError, ValueError, subprocess.CalledProcessError) as exc:
        parser.exit(1, f"REXX stack audit failed: {exc}\n")
    args.output.write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8")
    print(f"REXX synchronous upper bound {report['synchronous_upper_bound_bytes']:,} bytes"
          f" of {report['normal_stack_capacity_bytes']:,}")


if __name__ == "__main__":
    main()
