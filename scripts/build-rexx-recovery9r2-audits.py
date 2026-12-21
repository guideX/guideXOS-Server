"""Build and audit the three single-CPU IST profiles in fresh directories."""
import argparse
import hashlib
import json
import subprocess
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
KERNEL = ROOT / "kernel"


def sha(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--prefix", default="recovery9r2-audit")
    parser.add_argument("--reuse", action="store_true", help="incrementally rebuild existing profile directories")
    args = parser.parse_args()
    if not args.prefix.replace("-", "").isalnum():
        parser.error("prefix must be alphanumeric with optional hyphens")
    profiles = {
        "optin": [],
        "pf": ["EXTRA_CFLAGS=-fstack-usage -fcallgraph-info=su -DGXOS_REXX_RECOVERY8_PF_DIAGNOSTIC"],
        "timer": ["CPL3_DIAGNOSTIC=1", "CPL3_FAULT_RECOVERY_DIAGNOSTIC=1",
                  "S22R30_TIMER_PREEMPTION_DIAGNOSTIC=1"],
    }
    records = {}
    for profile, extra in profiles.items():
        directory = KERNEL / "build" / (args.prefix + "-" + profile)
        directory.mkdir(parents=True, exist_ok=args.reuse)
        relative = directory.relative_to(KERNEL).as_posix()
        flags = [] if profile == "pf" else ["EXTRA_CFLAGS=-fstack-usage -fcallgraph-info=su"]
        command = ["mingw32-make", "-j6", "ARCH=amd64", "SHELL=cmd.exe",
                   ".SHELLFLAGS=/d /s /c", f"BUILD_DIR={relative}",
                   f"LDFLAGS=-Tarch/amd64/linker.ld -no-pie --image-base=0x100000 -Map={relative}/kernel.map",
                   "REXX_INTEGRATION=1", *flags, *extra, "all", "rexx-compile-stack-audit"]
        with (directory / "build.log").open("wb") as log:
            subprocess.run(command, cwd=KERNEL, stdout=log, stderr=subprocess.STDOUT, check=True)
        audit = ["python", "-B", str(ROOT / "scripts/audit-rexx-ist-stack.py"),
                 "--object-dir", str(directory / "obj"), "--link-map", str(directory / "kernel.map"),
                 "--image", str(directory / "bin/kernel.pe"), "--profile", profile,
                 "--output", str(directory / "ist.json")]
        subprocess.run(audit, cwd=ROOT, check=True)
        compile_audit = ["python", "-B", str(ROOT / "scripts/audit-rexx-compile-stack.py"),
                         "--object-dir", str(directory / "obj"),
                         "--output", str(directory / "compile.json")]
        subprocess.run(compile_audit, cwd=ROOT, check=True)
        records[profile] = {"command": command, "sha256": {
            name: sha(directory / name) for name in
            ("bin/kernel.pe", "bin/kernel.elf", "kernel.map", "ist.json", "compile.json")}}
    (KERNEL / "build" / (args.prefix + "-manifest.json")).write_text(
        json.dumps(records, indent=2) + "\n", encoding="utf-8")


if __name__ == "__main__":
    main()
