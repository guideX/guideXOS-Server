"""Verify the protected continuation restores IF outside the guarded IST entry."""
import re
import subprocess
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]


def instructions(obj):
    listing = subprocess.check_output(
        ["objdump", "-d", "-Mintel", "--no-show-raw-insn", str(obj)], text=True)
    names = subprocess.check_output(["nm", "--defined-only", str(obj)], text=True)
    symbols = {name: int(addr, 16) for addr, name in
               re.findall(r"^([0-9a-f]+) [tT] (\S+)$", names, re.M)}
    code = [(int(addr, 16), re.sub(r"\s+", " ", ins.split("#")[0].strip()))
            for addr, ins in re.findall(r"^\s*([0-9a-f]+):\s+(.+)$", listing, re.M)]
    return symbols, code


def region(symbols, code, start, end):
    return [ins for addr, ins in code if symbols[start] <= addr < symbols[end]]


def restores_interrupts(code):
    return any(ins.split()[0] in ("popf", "popfq", "sti") for ins in code)


def verify_handoff(entry, continuation, exit_stub):
    if restores_interrupts(entry):
        raise ValueError("IF can be restored inside guarded IST handoff")
    if len(continuation) < 3 or not continuation[0].startswith("push QWORD PTR [rip") or \
            continuation[1] not in ("popf", "popfq") or continuation[2] != "pop r15":
        raise ValueError("Flags must be restored at the kernel continuation")
    if restores_interrupts(exit_stub):
        raise ValueError("Exit stub restores flags before the shared continuation")


def main():
    with tempfile.TemporaryDirectory() as temp:
        temp = Path(temp)
        for name in ("rexx_ist_entry.asm", "rexx_ist_entry_recovery9.asm", "protected_task.asm"):
            obj = temp / (name + ".o")
            subprocess.run(["nasm", "-f", "win64", str(ROOT / "kernel/arch/amd64" / name),
                            "-o", str(obj)], check=True)
            symbols, code = instructions(obj)
            if name == "protected_task.asm":
                continuation = region(symbols, code, "gxos_amd64_user_kernel_resume",
                                      "gxos_amd64_user_exit_stub")
                exit_stub = region(symbols, code, "gxos_amd64_user_exit_stub",
                                   "gxos_amd64_user_exit_stub_end")
                relocs = subprocess.check_output(["objdump", "-r", str(obj)], text=True)
                flag_refs = re.findall(
                    r"^([0-9a-f]+) IMAGE_REL_AMD64_REL32 +gxos_protected_task_kernel_resume_rflags$",
                    relocs, re.M)
                if symbols["gxos_amd64_user_kernel_resume"] + 2 not in [
                        int(offset, 16) for offset in flag_refs]:
                    raise ValueError("Continuation does not reference the saved flags")
            else:
                entry = region(symbols, code, "ist_admit.protected_recover", "ist_terminal")
                # Only the protected handoff may be checked here. IRET restores
                # the interrupted frame under the architectural return contract.
                if not entry or not entry[-1].startswith("jmp QWORD PTR [rip"):
                    raise ValueError("Missing protected continuation jump")
                if restores_interrupts(entry):
                    raise ValueError("Unsafe protected handoff")
                print("PASS", name, "guarded handoff keeps IF clear")
        verify_handoff(entry, continuation, exit_stub)
        try:
            verify_handoff(entry[:-1] + ["popf", entry[-1]], continuation, exit_stub)
        except ValueError:
            print("PASS negative control rejects early flags restoration")
        else:
            raise ValueError("Early restoration was accepted")
        print("PASS shared kernel continuation restores flags")


if __name__ == "__main__":
    main()
