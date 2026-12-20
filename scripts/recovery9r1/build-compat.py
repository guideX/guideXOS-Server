"""Build the separately flagged public-preview security compatibility probe."""
import argparse
import hashlib
import json
from pathlib import Path
import subprocess

root = Path(__file__).resolve().parents[2]
kernel = root / "kernel"
parser = argparse.ArgumentParser()
parser.add_argument("--name", required=True)
name = parser.parse_args().name
if not name.replace("-", "").replace("_", "").isalnum():
    parser.error("name must be alphanumeric with optional hyphens or underscores")
out = kernel / "build" / name
out.mkdir(parents=True, exist_ok=False)
relative = out.relative_to(kernel).as_posix()
command = ["mingw32-make", "-j6", "ARCH=amd64", "SHELL=cmd.exe", ".SHELLFLAGS=/d /s /c",
           f"BUILD_DIR={relative}",
           f"LDFLAGS=-Tarch/amd64/linker.ld -no-pie --image-base=0x100000 -Map={relative}/kernel.map",
           "REXX_INTEGRATION=1", "REXX_NATIVE_QUALIFICATION=1", "CPL3_DIAGNOSTIC=1",
           "CPL3_FAULT_RECOVERY_DIAGNOSTIC=1",
           "EXTRA_CFLAGS=-DGXOS_PUBLIC_PREVIEW_SECURITY_PROFILE", "all"]
with (out / "build.log").open("wb") as log:
    subprocess.run(command, cwd=kernel, stdout=log, stderr=subprocess.STDOUT, check=True)
files = ["bin/kernel.pe", "bin/kernel.elf", "kernel.map"]
manifest = {"command": command, "head": subprocess.check_output(
    ["git", "rev-parse", "HEAD"], cwd=root, text=True).strip(),
    "sha256": {name: hashlib.sha256((out / name).read_bytes()).hexdigest() for name in files}}
(out / "build.json").write_text(json.dumps(manifest, indent=2) + "\n")
