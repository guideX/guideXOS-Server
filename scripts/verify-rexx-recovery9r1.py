"""Verify the retained RECOVERY9 candidate without starting a guest."""
import argparse
import hashlib
import json
from pathlib import Path
import struct
import shutil
import subprocess

ROOT = Path(__file__).resolve().parents[1]


def sha(path):
    h = hashlib.sha256()
    with path.open("rb") as stream:
        for block in iter(lambda: stream.read(1024 * 1024), b""):
            h.update(block)
    return h.hexdigest()


def canonical_hash(value):
    return hashlib.sha256(json.dumps(value, sort_keys=True, separators=(",", ":")).encode()).hexdigest()


def run():
    parser = argparse.ArgumentParser()
    parser.add_argument("--build", type=Path, required=True)
    parser.add_argument("--media", type=Path, required=True)
    parser.add_argument("--output", type=Path, required=True)
    args = parser.parse_args()
    reference = json.loads((ROOT / "docs/rexx/evidence/recovery9/builds.json").read_text())
    media_reference = json.loads((ROOT / "docs/rexx/evidence/recovery9/media.json").read_text())
    checks = {}
    errors = []

    def check(name, actual, expected):
        checks[name] = {"actual": actual, "expected": expected, "pass": actual == expected}
        if actual != expected:
            errors.append(name)

    tracked = subprocess.check_output(
        ["git", "ls-files", "--cached", "--others", "--exclude-standard", "--",
         "kernel", "guidexos", "rexx_*.c", "rexx_*.h"], cwd=ROOT, text=True).splitlines()
    sources = {name for name in tracked if (ROOT / name).is_file() and
               (Path(name).suffix.lower() in {".c", ".cpp", ".h", ".asm", ".s", ".inc", ".mk", ".arch", ".json"}
                or Path(name).name == "Makefile")}
    check("source_inventory", sorted(sources) == sorted(reference["source_files"]), True)
    tools = {}
    hashes = {name: sha(ROOT / name) if (ROOT / name).is_file() else None
              for name in reference["source_files"]}
    check("source_set_sha256", canonical_hash(hashes), reference["source_set_sha256"])
    for name in ("g++", "gcc", "nasm", "ld", "objcopy", "mingw32-make"):
        version = subprocess.check_output([name, "--version"], text=True).splitlines()[0]
        executable = Path(shutil.which(name)).resolve()
        tools[name] = {"version": version, "path": str(executable), "sha256": sha(executable)}
        check("compiler:" + name, version, reference["tools"][name])
    for profile in ("default", "native"):
        directory = args.build / ("recovery9-repro-" + profile)
        for name, expected in reference["profiles"][profile]["sha256"].items():
            check(profile + ":" + name, sha(directory / name), expected)
        pe = (directory / "bin/kernel.pe").read_bytes()
        offset = struct.unpack_from("<I", pe, 0x3c)[0]
        check(profile + ":PE-machine", [pe[:2].hex(), pe[offset:offset+4].hex(),
              hex(struct.unpack_from("<H", pe, offset + 4)[0])], ["4d5a", "50450000", "0x8664"])
        elf = (directory / "bin/kernel.elf").read_bytes()
        check(profile + ":ELF-machine", [elf[:4].hex(), elf[4], elf[5],
              struct.unpack_from("<H", elf, 18)[0]], ["7f454c46", 2, 1, 62])
    media = args.media
    files = {p.relative_to(media).as_posix(): sha(p) for p in media.rglob("*")
             if p.is_file() and p != media / "media-manifest.json"}
    check("media_files_sha256", files == media_reference["files_sha256"], True)
    esp = {k: v for k, v in files.items() if k.startswith("esp/")}
    check("esp_tree_sha256", canonical_hash(esp), media_reference["esp_tree_sha256"])
    check("media_kernel_sha256", files.get("esp/kernel.elf"),
          reference["profiles"]["native"]["sha256"]["bin/kernel.elf"])
    command = ["python", "-B", str(ROOT / "scripts/verify-rexx-recovery9.py"),
               "--default-pe", str(args.build / "recovery9-repro-default/bin/kernel.pe"),
               "--native-pe", str(args.build / "recovery9-repro-native/bin/kernel.pe")]
    result = subprocess.run(command, capture_output=True, text=True, cwd=ROOT)
    check("linked_diagnostic_gate", result.returncode, 0)
    report = {"schema": "guidexos.rexx.recovery9r1.verification.v1",
              "result": "PASS" if not errors else "FAIL", "tools": tools, "checks": checks,
              "linked_gate_stdout": result.stdout, "linked_gate_stderr": result.stderr,
              "errors": errors}
    args.output.write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8")
    print(report["result"], "checks:", len(checks), "errors:", errors)
    return bool(errors)


if __name__ == "__main__":
    raise SystemExit(run())
