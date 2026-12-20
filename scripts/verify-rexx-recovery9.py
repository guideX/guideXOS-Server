"""Verify offline image gates and optionally classify a captured serial log."""
import argparse
import json
from pathlib import Path
import re
import subprocess

ROOT = Path(__file__).resolve().parents[1]
DIAG = "GXOS_REXX_RECOVERY9_NATIVE_DIAGNOSTIC"


def symbols(image):
    result = subprocess.check_output(["nm", str(image)], text=True)
    return {m[2]: int(m[1], 16) for line in result.splitlines()
            if (m := re.fullmatch(r"([0-9a-fA-F]+) \S (\S+)", line))}


def classify(path, scenario):
    text = path.read_text(errors="replace")
    lines = [line for line in text.splitlines()
             if line.startswith("[RECOVERY9-RESULT] scenario=" + scenario + " ")]
    if len(lines) != 1 or "[RECOVERY9-ARMED]" not in text:
        return "INCOMPLETE"
    line = lines[0]
    required = ["pass=1", "terminal=1", "cleanup=none"]
    if scenario == "nested":
        required += ["vector=6", "same_ist=3"]
        if "[RECOVERY9-NESTED-FIRST]" not in text:
            return "INCOMPLETE"
    else:
        vector = {"pf": 14, "df": 8, "ud": 6, "nmi": 2, "mc": 18}[scenario]
        required += [f"vector=0x{vector:016X}", "ist_match=1", "expected=1", "selectors=1"]
    fields = set(line.split())
    if not set(required) <= fields:
        return "FAIL"
    if scenario == "pf" and "[REXX-STACK-GUARD] fatal=1 policy=kernel-halt" not in text:
        return "INCOMPLETE"
    if scenario == "df" and "[DOUBLE-FAULT] emergency IST active; kernel halted" not in text:
        return "INCOMPLETE"
    # Injection provenance and QAC ownership require independent evidence.
    return "SERIAL_OBSERVED_REQUIRES_QAC_AND_INJECTION_PROVENANCE" if scenario in ("nmi", "mc") else "SERIAL_OBSERVED"


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--default-pe", type=Path)
    parser.add_argument("--native-pe", type=Path)
    parser.add_argument("--serial", type=Path)
    parser.add_argument("--scenario", choices=["pf", "df", "ud", "nested", "nmi", "mc"])
    args = parser.parse_args()
    if args.serial:
        if not args.scenario:
            parser.error("--serial requires --scenario")
        print(classify(args.serial, args.scenario))
        return
    if not args.default_pe or not args.native_pe:
        parser.error("provide both PE images or a serial log and scenario")
    original = (ROOT / "kernel/arch/amd64/rexx_ist_entry.asm").read_text()
    diagnostic = (ROOT / "kernel/arch/amd64/rexx_ist_entry_recovery9.asm").read_text()
    stripped, count = re.subn(r"%ifdef " + DIAG + r"\n.*?%endif\n", "", diagnostic,
                               flags=re.DOTALL)
    assert count == 2 and stripped == original, "R5 entry changed outside diagnostic blocks"
    default, native = symbols(args.default_pe), symbols(args.native_pe)
    assert not any("rexx" in s.lower() or s.startswith("gxos_ist_entry") or
                   s.startswith("gxos_recovery9") for s in default), "default gate failed"
    sites = ["gxos_recovery9_guard_site", "gxos_recovery9_ud_site",
             "gxos_recovery9_nested_ud_site", "gxos_ist_entry_begin", "gxos_ist_entry_end"]
    assert all(s in native for s in sites), "missing diagnostic symbols"
    for site in sites[1:3]:
        address = native[site]
        disassembly = subprocess.check_output(["objdump", "-d", f"--start-address={address:#x}",
                         f"--stop-address={address+2:#x}", str(args.native_pe)], text=True)
        assert "ud2" in disassembly, f"{site} is not UD2"
    address = native[sites[0]]
    disassembly = subprocess.check_output(["objdump", "-d", f"--start-address={address:#x}",
                     f"--stop-address={address+4:#x}", str(args.native_pe)], text=True)
    assert re.search(r"mov\s+\(.*\),%al", disassembly), "guard site is not a byte read"
    print(json.dumps({"offline_entry_equivalence": "PASS", "default_symbols": "PASS",
                      "hardware_trigger_opcodes": "PASS",
                      "sites": {s: hex(native[s]) for s in sites}}, indent=2))


if __name__ == "__main__":
    main()
