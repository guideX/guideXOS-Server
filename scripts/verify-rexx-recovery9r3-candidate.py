"""Compare rebuilt images with the recorded RECOVERY9R2 candidate."""
import argparse
import hashlib
import json
from pathlib import Path
import struct
import subprocess

ROOT = Path(__file__).resolve().parents[1]


def sha(data):
    return hashlib.sha256(data).hexdigest()


def normalize_pe(data):
    image = bytearray(data)
    pe = struct.unpack_from("<I", image, 0x3C)[0]
    if image[pe:pe + 4] != b"PE\0\0":
        raise ValueError("Invalid PE signature")
    image[pe + 8:pe + 12] = bytes(4)  # COFF timestamp
    image[pe + 88:pe + 92] = bytes(4)  # optional-header checksum
    return bytes(image)


def main():
    parser = argparse.ArgumentParser()
    for name in ("build", "reference-build", "output"):
        parser.add_argument("--" + name, type=Path, required=True)
    args = parser.parse_args()
    reference = json.loads((ROOT / "docs/rexx/evidence/recovery9r2/candidate-manifest.json").read_text())
    current = json.loads((args.build / "recovery9r3-repro-manifest.json").read_text())
    checks = {}

    def check(name, actual, expected):
        checks[name] = {"actual": actual, "expected": expected, "pass": actual == expected}

    check("source_set", current["source_set_sha256"], reference["source_set_sha256"])
    check("tools", current["tools"], reference["tools"])
    for profile in ("default", "native"):
        directory = args.build / ("recovery9r3-repro-" + profile) / "bin"
        old = args.reference_build / ("recovery9r2-candidate-" + profile) / "bin"
        elf = (directory / "kernel.elf").read_bytes()
        check(profile + "_elf", sha(elf), reference["profiles"][profile]["sha256"]["bin/kernel.elf"])
        pe, old_pe = (directory / "kernel.pe").read_bytes(), (old / "kernel.pe").read_bytes()
        check(profile + "_reference_pe", sha(old_pe), reference["profiles"][profile]["sha256"]["bin/kernel.pe"])
        check(profile + "_pe_normalized", sha(normalize_pe(pe)), sha(normalize_pe(old_pe)))
        checks[profile + "_pe_sha256"] = {"actual": sha(pe), "pass": True}
    optin = args.build / "recovery9r3-audit-optin/bin/kernel.pe"
    optin_symbols = subprocess.check_output(["nm", "--defined-only", str(optin)], text=True)
    check("optin_terminal_diagnostics_absent", "gxos_recovery9_" in optin_symbols, False)
    for profile in ("default", "native"):
        image = (args.build / ("recovery9r3-repro-" + profile) / "bin/kernel.elf").read_bytes()
        check(profile + "_terminal_diagnostic_strings", b"[RECOVERY9-RESULT]" in image,
              profile == "native")
    optin_image = optin.read_bytes()
    check("optin_terminal_diagnostic_strings", b"[RECOVERY9-RESULT]" in optin_image, False)
    macros = subprocess.check_output(["gcc", "-dM", "-E", "-DGXOS_BARE_METAL",
                                      "-DGXOS_REXX_INTEGRATION", str(ROOT / "rexx_vm.c")], text=True)
    check("kernel_vm_execution_disabled", "#define REXX_KERNEL_EXECUTION_DISABLED 1" in macros, True)
    gate = subprocess.run(["python", "-B", str(ROOT / "scripts/verify-rexx-recovery9.py"),
                           "--default-pe", str(args.build / "recovery9r3-repro-default/bin/kernel.pe"),
                           "--native-pe", str(args.build / "recovery9r3-repro-native/bin/kernel.pe")],
                          capture_output=True, text=True, check=False)
    check("linked_gate", gate.returncode, 0)
    passed = all(c["pass"] for c in checks.values())
    report = {"result": "PASS" if passed else "FAIL", "checks": checks,
              "linked_gate_stdout": gate.stdout,
              "pe_normalization": "COFF timestamp and optional-header checksum only"}
    args.output.write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8")
    print(report["result"])
    return 0 if passed else 1


if __name__ == "__main__":
    raise SystemExit(main())
