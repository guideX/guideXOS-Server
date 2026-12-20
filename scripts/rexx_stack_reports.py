"""Compiler reports and stack-graph checks for the Win64 REXX audits."""

from collections import Counter, defaultdict
from dataclasses import dataclass
from hashlib import sha256
import re
import subprocess


WIN64_RETURN_BYTES = 8


@dataclass(frozen=True)
class Frame:
    location: str
    byte_count: int
    kind: str
    object_name: str


@dataclass(frozen=True)
class MachineFunction:
    start: int
    code: str


def symbol(node):
    return node.rsplit(":", 1)[-1]


def text_digest(path):
    return sha256(path.read_text(encoding="utf-8").encode("utf-8")).hexdigest()


def read_reports(object_dir, object_names):
    definitions = {}
    edges = defaultdict(set)
    for name in object_names:
        obj = object_dir / name
        graph_frames = Counter()
        for record in obj.with_suffix(".ci").read_text(encoding="utf-8").splitlines():
            if record.startswith("node:"):
                node, label = re.search(r'title: "([^"]+)" label: "([^"]+)"', record).groups()
                data = re.search(r"\\n(.+?:\d+:\d+)\\n(\d+) bytes \(([^)]+)\)$", label)
                if not data:
                    # GCC emits label-only externals and some thunk nodes.
                    # The reachable-frame check rejects either if unresolved.
                    if not any(f"shape : {shape}" in record for shape in ("ellipse", "triangle")):
                        raise ValueError(f"Missing frame annotation on {node}")
                    continue
                if node in definitions:
                    raise ValueError(f"Multiple frame definitions for {node}")
                frame = Frame(data[1], int(data[2]), data[3], name)
                definitions[node] = frame
                graph_frames[(frame.location, frame.byte_count, frame.kind)] += 1
            elif record.startswith("edge:"):
                caller, callee = re.search(r'sourcename: "([^"]+)" targetname: "([^"]+)"', record).groups()
                edges[caller].add(callee)

        usage_frames = Counter()
        for record in obj.with_suffix(".su").read_text(encoding="utf-8").splitlines():
            description, size, kind = record.split("\t")
            location = re.match(r"(.+?:\d+:\d+):", description)[1]
            usage_frames[(location, int(size), kind)] += 1
        if usage_frames != graph_frames:
            raise ValueError(f"GCC stack-usage and callgraph frames disagree for {name}")
    return definitions, edges


def disassemble(objdump, path):
    listing = subprocess.check_output(
        [objdump, "-drw", "-Mintel", "--no-show-raw-insn", str(path)],
        encoding="utf-8",
    )
    parts = re.split(r"^([\da-f]+) <([^>]+)>:[ \t]*$", listing, flags=re.M)
    return {
        name: MachineFunction(int(start, 16), code)
        for start, name, code in zip(parts[1::3], parts[2::3], parts[3::3], strict=True)
    }


def read_unwind(objdump, path):
    listing = subprocess.check_output([objdump, "-p", str(path)], encoding="utf-8")
    parts = re.split(r"^\s+[\da-f]+ \(rva: [\da-f]+\): ([\da-f]+) - [\da-f]+$",
                     listing, flags=re.M)
    return {int(start, 16): code for start, code in zip(parts[1::2], parts[2::2], strict=True)}


def verify_prologue(frame, machine, unwind, *, transient_flags_push=False):
    unwind_start = unwind[machine.start]
    if "Flags: none" not in unwind_start or "Frame reg: none" not in unwind_start:
        raise ValueError(f"Unreviewed Win64 unwind form at {frame.location}")
    decrements = re.findall(r"\brsp = rsp - (0x[\da-f]+)", unwind_start)
    pushes = re.findall(r"pc\+0x[\da-f]+: push \w+", unwind_start)
    code_size = sum(int(n, 16) for n in decrements) + WIN64_RETURN_BYTES * len(pushes)
    if code_size + WIN64_RETURN_BYTES != frame.byte_count:
        raise ValueError(f"Unwind and GCC stack usage disagree at {frame.location}")

    # Reconcile the downward stack adjustments in the disassembly too. The
    # current closure uses push and fixed subtract, including the page probe.
    decrements = re.findall(r"^\s*[\da-f]+:\s+sub\s+rsp,(0x[\da-f]+)$",
                            machine.code, flags=re.M)
    pushes = re.findall(r"^\s*[\da-f]+:\s+push\s+\w+$", machine.code, flags=re.M)
    if sum(int(n, 16) for n in decrements) + WIN64_RETURN_BYTES * len(pushes) != code_size:
        raise ValueError(f"Machine stack adjustments disagree at {frame.location}")
    code = machine.code
    if transient_flags_push:
        # An explicitly reviewed inline push/pop does not appear in GCC's
        # frame or unwind data. Its caller must charge the transient slot.
        code, count = re.subn(r"^\s*[\da-f]+:\s+pushf\s*\n(?=\s*[\da-f]+:\s+pop\s+rax\b)",
                              "", code, flags=re.M)
        if count != 1:
            raise ValueError(f"Missing reviewed inline flags push at {frame.location}")
    if re.search(r"\b(?:enter|leave|alloca|pushf\w*|popf\w*)\b|\[rsp-|"
                 r"\b(?:mov|lea|and)\s+(?:e)?rsp,|\b(?:add|sub)\s+rsp,(?!0x[\da-f]+\b)",
                 code):
        raise ValueError(f"Unreviewed stack-relative instruction at {frame.location}")
    return code_size


def reachable_frames(starts, definitions, edges):
    pending = list(starts)
    reached = set()
    while pending:
        node = pending.pop()
        if node in reached:
            continue
        frame = definitions.get(node)
        if frame is None or frame.kind != "static":
            raise ValueError(f"Missing or nonstatic reachable frame: {node}")
        reached.add(node)
        pending.extend(edges.get(node, ()))
    return reached


def verify_machine_edges(definitions, edges, reached, machine, address_only=None,
                         indirect_slots=None):
    """Cross-check named transfers and relocations against the GCC graph."""
    counts = Counter()
    for node in reached:
        name = symbol(node)
        blocks = machine[definitions[node].object_name]
        targets = {symbol(callee) for callee in edges.get(node, ())}
        address_references = (address_only or {}).get(node, ())
        resolved_slots = (indirect_slots or {}).get(node, ())
        for line in blocks[name].code.splitlines():
            relocations = re.findall(r"IMAGE_REL_AMD64_\w+\s+([\w.$]+)", line)
            for target in (r.removeprefix(".refptr.") for r in relocations if r.startswith(".refptr.")):
                if target not in targets and target not in address_references:
                    raise ValueError(f"Unaccounted object relocation {name} -> {target}")
                counts["linker_resolved_references"] += 1

            instruction = re.match(r"\s*[\da-f]+:\s+(?:(?:rex.W|notrack)\s+)?(call|jmp|lea)\s+(.+)", line)
            if not instruction:
                continue
            op, operands = instruction.groups()
            if relocations:
                if op != "lea":
                    for target in relocations:
                        slot = (op, operands.split("#", 1)[0].strip(), target)
                        if slot in resolved_slots:
                            counts["resolved_indirect_slot_transfers"] += 1
                        elif target.removeprefix(".refptr.") not in targets:
                            raise ValueError(f"Unaccounted transfer relocation {name} -> {target}")
                continue
            named = re.search(r"<([^>+]+)>", operands)
            if named and named[1] in blocks and (named[1] != name or op == "call"):
                if named[1] not in targets and not (op == "lea" and named[1] in address_references):
                    raise ValueError(f"Unaccounted local function reference {name} -> {named[1]}")
                counts["local_function_references"] += 1
            if op == "call" and not named:
                if not targets:
                    raise ValueError(f"Machine call in graph leaf {name}")
                counts["register_calls_with_graph_targets"] += 1
    return dict(sorted(counts.items()))


def weigh_paths(definitions, edges, charging, limits, starts):
    """Maximum live charge, taking the maximum over sequential callees."""
    done = {}
    active = set()

    def weigh(node, available):
        group = charging.get(node)
        if group is not None:
            if available[group] == 0:
                return 0, None
            available = available[:group] + (available[group] - 1,) + available[group + 1:]
        key = (node, available)
        if key in done:
            return done[key][0], key
        if key in active:
            raise ValueError(f"Reachable cycle without a nesting charge at {node}")
        active.add(key)
        child_peak, child_key = (0, None)
        for child in sorted(edges.get(node, ())):
            cost, next_key = weigh(child, available)
            if cost > child_peak:
                child_peak, child_key = cost, next_key
        active.remove(key)
        # Charge an additional return slot per frame, even when GCC's usage
        # includes it or a sibling call reuses its caller's slot.
        cost = definitions[node].byte_count + WIN64_RETURN_BYTES + child_peak
        done[key] = cost, child_key
        return cost, key

    totals = {}
    for root in starts:
        total, witness = weigh(root, limits)
        path = []
        while witness is not None:
            path.append(symbol(witness[0]))
            witness = done[witness][1]
        totals[symbol(root)] = {
            "bytes": total,
            "activation_counts": dict(sorted(Counter(path).items())),
            "witness": path,
        }
    return totals, len(done)
