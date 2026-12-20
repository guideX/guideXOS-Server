"""Build separate default and native diagnostic AMD64 images without cleaning."""
import argparse
import hashlib
import json
from pathlib import Path
import re
import subprocess

ROOT = Path(__file__).resolve().parents[1]
KERNEL = ROOT / "kernel"


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def output(args, cwd=ROOT):
    return subprocess.check_output(args, cwd=cwd, text=True).strip()


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--prefix", default="recovery9-repro")
    args = parser.parse_args()
    if not re.fullmatch(r"[A-Za-z0-9_-]+", args.prefix):
        parser.error("prefix must contain only letters, digits, underscores or hyphens")
    profiles = {
        "default": [],
        "native": ["REXX_INTEGRATION=1", "REXX_NATIVE_QUALIFICATION=1",
                   "CPL3_DIAGNOSTIC=1", "CPL3_FAULT_RECOVERY_DIAGNOSTIC=1"],
    }
    dirs = {name: KERNEL / "build" / (args.prefix + "-" + name) for name in profiles}
    if any(path.exists() for path in dirs.values()):
        parser.error("output exists; choose a fresh prefix")
    sources = output(["git", "ls-files", "--cached", "--others", "--exclude-standard",
                      "--", "kernel", "guidexos", "rexx_*.c", "rexx_*.h"]).splitlines()
    hashes = {}
    for name in sorted(set(sources)):
        path = ROOT / name
        if path.is_file() and (path.suffix.lower() in {".c", ".cpp", ".h", ".asm", ".s",
                                                       ".inc", ".mk", ".arch", ".json"}
                               or path.name == "Makefile"):
            hashes[name] = digest(path)
    source_hash = hashlib.sha256(json.dumps(hashes, sort_keys=True,
                              separators=(",", ":")).encode()).hexdigest()
    manifest = {
        "schema": "guidexos.rexx.recovery9.build.v1",
        "base_head": output(["git", "rev-parse", "HEAD"]),
        "source_set_sha256": source_hash, "source_files": hashes,
        "tools": {tool: output([tool, "--version"]).splitlines()[0]
                  for tool in ["g++", "gcc", "nasm", "ld", "objcopy", "mingw32-make"]},
        "python": output(["python", "--version"]), "profiles": {},
    }
    for name, flags in profiles.items():
        directory = dirs[name]
        directory.mkdir(parents=True)
        relative = directory.relative_to(KERNEL).as_posix()
        command = ["mingw32-make", "-j6", "ARCH=amd64", "SHELL=cmd.exe",
                   ".SHELLFLAGS=/d /s /c", f"BUILD_DIR={relative}",
                   f"LDFLAGS=-Tarch/amd64/linker.ld -no-pie --image-base=0x100000 -Map={relative}/kernel.map",
                   *flags, "all"]
        with (directory / "build.log").open("wb") as log:
            subprocess.run(command, cwd=KERNEL, stdout=log, stderr=subprocess.STDOUT,
                           check=True)
        files = ["bin/kernel.pe", "bin/kernel.elf", "kernel.map"]
        manifest["profiles"][name] = {
            "command": command, "sha256": {f: digest(directory / f) for f in files}}
    (KERNEL / "build" / (args.prefix + "-manifest.json")).write_text(
        json.dumps(manifest, indent=2) + "\n", encoding="utf-8")


if __name__ == "__main__":
    main()
