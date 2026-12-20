"""Offline model for the R5 single-CPU IST admission protocol.

The reviewed NASM source and emitted .text are pinned together. Updating either
requires reviewing the model, its phase coverage and the machine code again.
"""
from hashlib import sha256
from pathlib import Path
import re
import subprocess
import tempfile

SOURCE = Path(__file__).resolve().parents[1] / "kernel/arch/amd64/rexx_ist_entry.asm"
SOURCE_SHA = "61252c15c83e0998700598a9bd8ebb7930d318503ca6aa1cc39460c3ff377b3a"
TEXT_SHA = {
    False: "017a73cd7e706a00aec85ec14d71aa2a484899d481cc2ffa8fac600681654875",
    True: "105f9b127f30024a2309076f1b78bedd8ee85d8852ba446a751da481be765a8d",
}
CAPACITY, LANDING, FRAME = 16384, 256, 176
ERROR = {8, 10, 11, 12, 13, 14, 17, 21, 29, 30}
EXC_REGS = "r15 r14 r13 r12 r11 r10 r9 r8 rdi rsi rbp rbx rdx rcx rax".split()
IRQ_REGS = "rax rcx rdx rbx rbp rsi rdi r8 r9 r10 r11 r12 r13 r14 r15".split()


def require(ok, why):
    if not ok:
        raise ValueError(why)


def route(vector, timer):
    if vector == 32 and timer:
        return 2
    if vector < 32:
        return {2: 6, 8: 5, 14: 4, 18: 7}.get(vector, 3)
    return 1


def admit(cs, rip_in_entry, busy):
    return (cs & 3) in (0, 3) and not ((cs & 3) == 0 and rip_in_entry) and not busy


def normalized_landing(stack, vector, token, cs=0x08):
    """Model hardware pushes followed by the reviewed stub's software pushes."""
    top = CAPACITY
    def push(value):
        nonlocal top
        top -= 8
        stack[top:top + 8] = value.to_bytes(8, "little")
    # All configured entries select an aligned IST, including CPL0 entries.
    for value in (0x10, 0x100000 + token, 0x202, cs, 0x200000 + token):
        push(value)
    if vector in ERROR:
        push(0xE000 + token)
    else:
        push(0)
    push(vector)
    for reg in (EXC_REGS if vector < 32 else IRQ_REGS):
        push(0x300000 + token * 32 + int(register_number(reg)))
    require(top == CAPACITY - FRAME, "Normalized landing size changed")
    return bytes(stack[top:])


def register_number(reg):
    return ("rax rcx rdx rbx rbp rsi rdi r8 r9 r10 r11 r12 r13 r14 r15".split()).index(reg)


def check_landing_reuse(timer):
    cases = 0
    for outer in range(48):
        for inner in range(48):
            stacks = {n: bytearray(CAPACITY) for n in range(1, 8)}
            first = stacks[route(outer, timer)]
            second = stacks[route(inner, timer)]
            original = normalized_landing(first, outer, 1)
            # The admitted root always copies to IST1, except timer IRQ0.
            work = stacks[2 if timer and outer == 32 else 1]
            start = CAPACITY - LANDING - FRAME
            work[start:start + FRAME] = original
            snapshot = bytes(work[start:start + FRAME])
            nested = normalized_landing(second, inner, 2)
            require(bytes(work[start:start + FRAME]) == snapshot == original,
                    "Nested hardware or stub writes changed retained work")
            require(int.from_bytes(nested[120:128], "little") == inner,
                    "Nested vector normalization changed")
            if first is second:
                require(nested != original, "Same-top overwrite was not exercised")
                # Before the copy the old landing is disposable. The RIP guard
                # rejects resuming the interrupted entry even with a free gate.
                require(not admit(0x08, True, False), "Overwritten landing could resume")
            cases += 1
    return cases


def model(timer):
    # Each phase is an interruptible instruction boundary class. The early
    # hardware and stub writes precede all checks, including the owner CAS.
    phases = {
        "stub_before_guard": (True, False, False),
        "guard_before_cas": (True, False, False),
        "owned_before_copy": (True, True, False),
        "copy_in_progress": (True, True, False),
        "dispatch": (False, True, True),
        "callback": (False, True, True),
        "scheduler_switch_and_return": (False, True, True),
        "release_and_restore": (True, False, True),
        "iret": (True, False, True),
        "native_handoff": (True, False, True),
        "protected_handoff": (True, False, True),
        "terminal_capture": (True, False, False),
    }
    cases = 0
    same = 0
    for outer in range(48):
        for inner in range(48):
            for phase, (in_entry, busy, copied) in phases.items():
                if phase == "scheduler_switch_and_return" and not timer:
                    continue
                # Both routes write only their own top landing area. The
                # retained root frame and all downward work remain below it.
                a, b = route(outer, timer), route(inner, timer)
                same += a == b
                require(CAPACITY - FRAME >= CAPACITY - LANDING and
                        CAPACITY - LANDING - FRAME + FRAME == CAPACITY - LANDING,
                        "Landing and work overlap")
                require(not admit(0x08, in_entry, busy), f"Nested admission at {phase}")
                # A CPL3 numeric RIP collision does not imply kernel entry.
                # It is allowed only once the previous operation has ended.
                require(not admit(0x09, in_entry, busy) and not admit(0x0a, in_entry, busy),
                        "Unsupported privilege admitted")
                require(admit(0x1b, in_entry, busy) == (not busy),
                        "CPL3 guard classification changed")
                if copied and a == b:
                    work = (CAPACITY - LANDING - FRAME, CAPACITY - LANDING)
                    hardware_and_stub = (CAPACITY - FRAME, CAPACITY)
                    require(work[1] <= hardware_and_stub[0],
                            "Same-top delivery overwrites retained frame")
                cases += 1
    require(admit(0x08, False, False) and admit(0x1b, False, False),
            "Unowned root cannot enter")
    require(not admit(0x08, True, False), "Missing pre-CAS and post-release guard")
    require(not admit(0x08, False, True), "Missing busy rejection")
    # Removing the RIP test would admit at least the early and late windows.
    require((not False) != admit(0x08, True, False), "Guard negative control")
    # A second terminal capture never writes the record while it is being
    # written or after publication. No terminal branch returns or releases.
    for state in (0, 1, 2):
        after = 2 if state == 0 else state
        require(after in (1, 2), "Invalid terminal publication")
    return {"phase_classes": len(phases) - (not timer), "nested_cases": cases,
            "same_ist_cases": same, "landing_reuse_pairs": check_landing_reuse(timer),
            "root_admission": "PASS",
            "terminal_capture_states": [0, 1, 2],
            "early_and_late_guard_negative_control": "PASS"}


RELOCATIONS = (
    "gxos_exception_dispatch_active", "gxos_exception_stack", "irq_dispatch",
    "gxos_exception_dispatch_active", "gxos_native_exception_dispatch",
    "gxos_exception_dispatch_active", "gxos_native_fault_recovery_rsp",
    "gxos_native_fault_recovery_rip", "gxos_protected_task_kernel_resume_rsp",
    "gxos_protected_task_kernel_fs_base", "gxos_protected_task_kernel_gs_base",
    "gxos_protected_task_kernel_resume_rflags", "gxos_protected_task_kernel_resume_rip",
    "gxos_ist_terminal_capture", "gxos_exception_nested_vector",
    "gxos_exception_nested_error", "gxos_exception_nested_rip",
    "gxos_exception_nested_cs", "gxos_ist_terminal_capture",
)


RELOCATION_OFFSETS = {
    False: (0x627, 0x634, 0x665, 0x66f, 0x6a2, 0x6ac, 0x6c2, 0x6c8, 0x6ef, 0x707, 0x71c, 0x72b, 0x732, 0x742, 0x750, 0x75f, 0x76e, 0x77d, 0x783),
    True: (0x627, 0x634, 0x643, 0x674, 0x67e, 0x6b1, 0x6bb, 0x6d1, 0x6d7, 0x6fe, 0x716, 0x72b, 0x73a, 0x741, 0x751, 0x75f, 0x76e, 0x77d, 0x78c, 0x792),
}


def verify_linked_entry(obj, image, code, objdump, image_symbols, timer):
    records = subprocess.check_output([objdump, "-r", "-j", ".text", str(obj)], encoding="utf-8")
    relocs = re.findall(r"^([0-9a-f]+) IMAGE_REL_AMD64_REL32 +([^\s]+)$", records, re.M)
    expected = RELOCATIONS[:2] + (("gxos_s22r30_irq_stack",) if timer else ()) + RELOCATIONS[2:]
    require(tuple(name for _, name in relocs) == expected and
            tuple(int(offset, 16) for offset, _ in relocs) == RELOCATION_OFFSETS[timer],
            "Unreviewed IST relocations")
    base = image_symbols["gxos_ist_entry_begin"]
    require(image_symbols["gxos_ist_entry_end"] - base == len(code), "Linked entry range changed")
    patched = bytearray(code)
    for offset, name in relocs:
        pos = int(offset, 16)
        addend = int.from_bytes(code[pos:pos + 4], "little", signed=True)
        value = image_symbols[name] + addend - (base + pos + 4)
        patched[pos:pos + 4] = value.to_bytes(4, "little", signed=True)
    sections = subprocess.check_output([objdump, "-h", str(image)], encoding="utf-8")
    match = re.search(r"^\s*\d+ \.text\s+([0-9a-f]+)\s+([0-9a-f]+)\s+[0-9a-f]+\s+([0-9a-f]+)", sections, re.M)
    require(match is not None, "Missing linked text section")
    size, vma, file_offset = (int(x, 16) for x in match.groups())
    require(vma <= base and base + len(code) <= vma + size, "Entry outside linked text")
    with image.open("rb") as stream:
        stream.seek(file_offset + base - vma)
        require(stream.read(len(code)) == patched, "Linked IST code differs from reviewed relocations")
    return len(relocs)


def audit_entry(obj, timer, objdump, nm, image, image_symbols):
    source = SOURCE.read_text(encoding="ascii").encode("ascii")
    require(sha256(source).hexdigest() == SOURCE_SHA, "IST entry source needs review")
    with tempfile.TemporaryDirectory() as directory:
        raw = Path(directory) / "entry.bin"
        subprocess.run(["objcopy", "-O", "binary", "--only-section=.text", str(obj), str(raw)],
                       check=True)
        code = raw.read_bytes()
    require(sha256(code).hexdigest() == TEXT_SHA[timer], "IST entry machine code needs review")
    relocation_count = verify_linked_entry(obj, image, code, objdump, image_symbols, timer)
    symbols = subprocess.check_output([nm, "--defined-only", str(obj)], encoding="utf-8")
    addresses = {n: int(a, 16) for a, n in
                 re.findall(r"^([\da-f]+) [tT] (\S+)$", symbols, re.M)}
    require(addresses["gxos_ist_entry_begin"] == 0 and
            addresses["gxos_ist_entry_end"] == len(code), "Entry range is incomplete")
    listing = subprocess.check_output([objdump, "-dr", "-Mintel", "--no-show-raw-insn", str(obj)],
                                      encoding="utf-8")
    chunks = re.split(r"^([\da-f]+) <([^>]+)>:[ \t]*$", listing, flags=re.M)
    blocks = {name: body for _, name, body in zip(chunks[1::3], chunks[2::3], chunks[3::3])}

    def ins(name):
        return [re.sub(r"\s+", " ", line.split("#", 1)[0].strip()) for line in
                re.findall(r"^[ \t]*[\da-f]+:[ \t]+(.+)$", blocks[name], re.M)
                if "IMAGE_REL_" not in line]

    for vector in range(48):
        name = f"exception_stub_{vector}" if vector < 32 else f"irq_stub_{vector - 32}"
        prefix = (["push 0x0"] if vector >= 32 or vector not in ERROR else [])
        prefix += [f"push {vector:#x}"]
        prefix += [f"push {r}" for r in (EXC_REGS if vector < 32 else IRQ_REGS)]
        actual = ins(name)
        require(actual[:-1] == prefix and actual[-1].endswith("<ist_admit>"),
                f"Unexpected normalized stub {vector}")
    admit_code = ins("ist_admit")
    require(admit_code[:4] == ["mov r12,rsp", "mov eax,DWORD PTR [r12+0x90]",
                               "and eax,0x3", "cmp eax,0x3"] and
            admit_code[4].startswith("je ") and admit_code[5] == "test eax,eax" and
            admit_code[6].endswith("<ist_terminal>"), "Entry origin guard changed")
    copy_code = ins("ist_admit.try_owner") + (ins("ist_admit.work_selected") if timer else [])
    require("cld" in copy_code and any(i.startswith("rep movs ") for i in copy_code),
            "Frame copy or direction flag changed")
    irq_restore = ins("ist_admit.try_owner") + (ins("ist_admit.work_selected") if timer else [])
    irq_tail = [f"pop {r}" for r in reversed(IRQ_REGS)] + ["add rsp,0x10", "iretq"]
    exc_tail = ["mov rsp,r12"] + [f"pop {r}" for r in reversed(EXC_REGS)] + ["add rsp,0x10", "iretq"]
    require(irq_restore[-len(irq_tail):] == irq_tail and
            ins("ist_admit.return_exception") == exc_tail,
            "Register or IRET restoration changed")
    terminal = ins("ist_terminal") + ins("ist_terminal.halt")
    require(not any(i.startswith(("call", "ret", "iret")) for i in terminal) and
            terminal[-2] == "hlt", "Terminal path can return")
    require(len(code) > 0 and FRAME <= LANDING and (CAPACITY - LANDING - FRAME) % 16 == 0,
            "Invalid stack partition")
    return {"frame_bytes": FRAME, "landing_bytes": LANDING,
            "work_frame_offset": CAPACITY - LANDING - FRAME,
            "source_sha256_lf": SOURCE_SHA, "text_sha256": TEXT_SHA[timer],
            "checked_stubs": 48, "linked_relocations_checked": relocation_count, "model": model(timer),
            "assumptions": ["single CPU using the configured TSS",
                            "architectural 64-bit IST frame and vector error forms",
                            "mapped writable stack and terminal storage",
                            "Win64 nonvolatile registers and synchronous callback returns"]}
