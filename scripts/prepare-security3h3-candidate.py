#!/usr/bin/env python3
"""Stage a new isolated SECURITY3H-3 candidate from completed builds."""
import hashlib
import json
import shutil
import subprocess
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
BASE = ROOT / "out/validation/security3h3"
PREVIOUS = ROOT / "out/validation/security3h2/candidate"
QEMU = Path(r"C:\Program Files\qemu\qemu-system-x86_64.exe")
CODE = Path(r"C:\Program Files\qemu\share\edk2-x86_64-code.fd")

def sha(path):
    h = hashlib.sha256()
    with path.open("rb") as f:
        for block in iter(lambda: f.read(1024 * 1024), b""):
            h.update(block)
    return h.hexdigest()

def tree(root):
    files = sorted((p for p in root.rglob("*") if p.is_file()),
                   key=lambda p: p.relative_to(root).as_posix().casefold())
    rows = [f"{p.relative_to(root).as_posix()}\t{p.stat().st_size}\t{sha(p)}" for p in files]
    return hashlib.sha256("\n".join(rows).encode()).hexdigest(), len(files)

def main():
    candidate = BASE / "candidate-v3"
    if candidate.exists():
        raise SystemExit("Candidate already exists; preserve it and choose a new output directory.")
    proof = ROOT / "kernel/build/security3h3-proof/bin/kernel.elf"
    normal = ROOT / "kernel/build/security3h3-normal/bin/kernel.elf"
    fixture = BASE / "recoveryuifixture.elf"
    for p in (proof, normal, fixture, PREVIOUS / "vars.fd", QEMU, CODE):
        if not p.is_file():
            raise SystemExit(f"Missing artifact: {p}")
    previous_manifest = json.loads((PREVIOUS.parent / "candidate-manifest.json").read_text())
    if tree(PREVIOUS / "ESP") != (previous_manifest["espTreeSha256"], previous_manifest["espFileCount"]):
        raise SystemExit("Historical candidate hash mismatch.")
    def ignore(directory, names):
        return ["RecoveryFixture"] if Path(directory).name == "Apps" else []
    shutil.copytree(PREVIOUS / "ESP", candidate / "ESP", ignore=ignore)
    shutil.copy2(proof, candidate / "ESP/kernel.elf")
    app = candidate / "ESP/Apps/RecoveryUIFixture"
    (app / "bin/amd64").mkdir(parents=True)
    shutil.copy2(fixture, app / "bin/amd64/recoveryuifixture.elf")
    shutil.copy2(ROOT / "sdk/samples/recoveryuifixture/app.json", app / "app.json")
    shutil.copy2(PREVIOUS / "vars.fd", candidate / "vars.fd")
    digest, count = tree(candidate / "ESP")
    manifest = {
        "version": 1, "sourceCommit": subprocess.check_output(
            ["git", "rev-parse", "HEAD"], cwd=ROOT, text=True).strip(),
        "sourceDirty": bool(subprocess.check_output(["git", "status", "--porcelain"], cwd=ROOT)),
        "kernelSha256": sha(proof), "normalKernelSha256": sha(normal),
        "fixtureSha256": sha(fixture), "varsSha256": sha(candidate / "vars.fd"),
        "bootloaderSha256": previous_manifest["bootloaderSha256"],
        "qemuSha256": sha(QEMU), "codeSha256": sha(CODE),
        "espTreeSha256": digest, "espFileCount": count,
        "proofFlags": ["GXOS_SECURITY3H3_UI_DIAGNOSTIC", "GXOS_NATIVE_SCHEDULER_SELFTEST_ACTIVE"],
        "mbedTls": "4.1.0", "tfPsaCrypto": "1.1.0",
        "proofBuildLogSha256": sha(BASE / "proof-build.log"),
        "normalBuildLogSha256": sha(BASE / "normal-build.log"),
    }
    (BASE / "candidate-v3-manifest.json").write_text(json.dumps(manifest, indent=2) + "\n")
    print(json.dumps(manifest, indent=2))

if __name__ == "__main__":
    main()
