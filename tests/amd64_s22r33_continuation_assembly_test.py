from __future__ import annotations

import pathlib
import re


ROOT = pathlib.Path(__file__).resolve().parents[1]
ASSEMBLY = ROOT / "kernel" / "arch" / "amd64" / "protected_task.asm"
REGISTERS = ("r15", "r14", "r13", "r12", "rdi", "rsi", "rbx", "rbp")


def require(condition: bool, message: str) -> None:
    if not condition:
        raise AssertionError(message)


def main() -> None:
    source = ASSEMBLY.read_text(encoding="utf-8")
    bss = source.split("section .bss align=16", 1)[1]
    require("align 16\ngxos_amd64_user_entry_stack_bottom:" in bss,
            "user-entry stack lost its required 16-byte base alignment")
    require("align 16\nglobal gxos_s22r33_cleanup_stack_bottom" in bss and
            "gxos_s22r33_cleanup_stack_bottom:\n    resb 16384\n"
            "gxos_s22r33_cleanup_stack_top:" in bss,
            "S22R33 lifecycle work lost its isolated, aligned stack")
    enter = source.split("gxos_amd64_enter_user:", 1)[1].split(
        "gxos_amd64_user_kernel_resume:", 1)[0]
    resume = source.split("gxos_amd64_user_kernel_resume:", 1)[1].split(
        "; CPL3-only vector 0x80 gate", 1)[0]
    require("%ifdef GXOS_ENABLE_S22R33_ISOLATION_DIAGNOSTIC" in enter,
            "S22R33 enter-user save gate is missing")
    require("%ifdef GXOS_ENABLE_S22R33_ISOLATION_DIAGNOSTIC" in resume,
            "S22R33 reusable-resume branch is missing")
    diagnostic_resume = resume.split(
        "%ifdef GXOS_ENABLE_S22R33_ISOLATION_DIAGNOSTIC", 1)[1].split(
            "%else", 1)[0]
    default_resume = resume.split("%else", 1)[1].split("%endif", 1)[0]

    return_address = "gxos_protected_task_kernel_resume_return_address"
    require("mov rax, [rsp + 64]" in enter and
            f"mov [rel {return_address}], rax" in enter,
            "original caller return address is not saved outside the stack")
    require(f"mov rax, [rel {return_address}]" in diagnostic_resume and
            "mov [rsp], rax" in diagnostic_resume,
            "S22R33 reusable return does not restore the original caller address")
    require(re.search(rf"{return_address}:\s*resq\s+1", source, re.I) is not None,
            "stable caller return-address storage is missing")

    for register in REGISTERS:
        symbol = f"gxos_protected_task_kernel_resume_{register}"
        store = re.compile(rf"mov\s+\[rel\s+{symbol}\],\s*{register}\b", re.I)
        restore = re.compile(rf"mov\s+{register},\s*\[rel\s+{symbol}\]", re.I)
        require(store.search(enter) is not None,
                f"{register} is not saved outside the reusable continuation stack")
        require(restore.search(diagnostic_resume) is not None,
                f"{register} is not restored by the S22R33 continuation")
        require(re.search(rf"{symbol}:\s*resq\s+1", source, re.I) is not None,
                f"stable storage for {register} is missing")

    require(not re.search(r"\bpop\s+", diagnostic_resume, re.I),
            "S22R33 continuation still pops state from the reusable stack frame")
    require("mov rsp, [rel gxos_protected_task_kernel_resume_rsp]" in diagnostic_resume,
            "S22R33 continuation does not restore the saved stack base")
    require("lea rsp, [rsp + 64]" in diagnostic_resume,
            "S22R33 continuation does not skip the saved register slots")
    require(re.search(r"\bret\b", diagnostic_resume, re.I) is not None,
            "S22R33 continuation does not return to the C++ caller")
    require(all(re.search(rf"\bpop\s+{register}\b", default_resume, re.I)
                for register in REGISTERS),
            "default-off continuation no longer restores its original stack frame")
    cleanup = source.split("gxos_amd64_call_s22r33_cleanup_stack:", 1)[1].split(
        "%endif", 1)[0]
    require("    cli" in cleanup and
            "lea rsp, [rel gxos_s22r33_cleanup_stack_top]" in cleanup and
            "    and rsp, -16" in cleanup and "    call r12" in cleanup and
            "    hlt" in cleanup,
            "S22R33 cleanup stack helper does not isolate and contain lifecycle work")
    print("S22R33 reusable kernel continuation assembly audit: PASS")


if __name__ == "__main__":
    main()
