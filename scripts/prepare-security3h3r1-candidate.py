#!/usr/bin/env python3
"""Stage an isolated SECURITY3H3R1 candidate without changing prior evidence."""
import hashlib
import json
import shutil
import subprocess
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
BASE = ROOT / "out/validation/security3h3r1"
SOURCE_CANDIDATE = ROOT / "out/validation/security3h3/candidate-v3"
SOURCE_MANIFEST = ROOT / "out/validation/security3h3/candidate-v3-manifest.json"
FIXTURE_STAGE = BASE / "fixture-stage-v3"
FIXTURE_BUILD_LOG = BASE / "fixture-build-v3.log"
KERNEL_PROOF = ROOT / "kernel/build/security3h3r1-proof-complete/bin/kernel.elf"
KERNEL_NORMAL = ROOT / "kernel/build/security3h3r1-normal-complete/bin/kernel.elf"
FIXTURE_SOURCE = ROOT / "sdk/samples/security3h3r1recoverypilot"
QEMU = Path(r"C:\Program Files\qemu\qemu-system-x86_64.exe")
CODE = Path(r"C:\Program Files\qemu\share\edk2-x86_64-code.fd")


def sha(path):
    h = hashlib.sha256()
    with Path(path).open("rb") as f:
        for block in iter(lambda: f.read(1024 * 1024), b""):
            h.update(block)
    return h.hexdigest()


def tree(root):
    files = sorted((p for p in Path(root).rglob("*") if p.is_file()),
                   key=lambda p: p.relative_to(root).as_posix().casefold())
    rows = [f"{p.relative_to(root).as_posix()}\t{p.stat().st_size}\t{sha(p)}"
            for p in files]
    return hashlib.sha256("\n".join(rows).encode()).hexdigest(), len(files)


def main():
    candidate = BASE / "candidate-v3"
    if candidate.exists():
        raise SystemExit("Candidate already exists; preserve it and choose another version.")
    source_esp = SOURCE_CANDIDATE / "ESP"
    if not source_esp.is_dir():
        raise SystemExit(f"Missing inherited ESP directory: {source_esp}")
    for path in (SOURCE_CANDIDATE / "vars.fd", SOURCE_MANIFEST,
                 KERNEL_PROOF, KERNEL_NORMAL, FIXTURE_STAGE / "app.json",
                 FIXTURE_STAGE / "bin/amd64/schedulerpreemptionpilot.elf",
                 QEMU, CODE):
        if not path.is_file():
            raise SystemExit(f"Missing input artifact: {path}")

    previous = json.loads(SOURCE_MANIFEST.read_text())
    if tree(SOURCE_CANDIDATE / "ESP") != (
            previous["espTreeSha256"], previous["espFileCount"]):
        raise SystemExit("Inherited SECURITY3H-3 ESP hash mismatch.")
    if sha(SOURCE_CANDIDATE / "vars.fd") != previous["varsSha256"]:
        raise SystemExit("Inherited SECURITY3H-3 VARS hash mismatch.")

    def ignore(directory, names):
        return [name for name in names
                if Path(directory).name == "Apps" and
                name.casefold() == "schedulerpreemptionpilot"]

    shutil.copytree(SOURCE_CANDIDATE / "ESP", candidate / "ESP", ignore=ignore)
    shutil.copy2(KERNEL_PROOF, candidate / "ESP/kernel.elf")
    app = candidate / "ESP/Apps/SchedulerPreemptionPilot"
    app.mkdir(parents=True)
    shutil.copy2(FIXTURE_STAGE / "app.json", app / "app.json")
    (app / "bin/amd64").mkdir(parents=True)
    fixture = FIXTURE_STAGE / "bin/amd64/schedulerpreemptionpilot.elf"
    shutil.copy2(fixture, app / "bin/amd64/schedulerpreemptionpilot.elf")
    shutil.copy2(SOURCE_CANDIDATE / "vars.fd", candidate / "vars.fd")

    build_identity = "\n".join((
        "SECURITY3H3R1 isolated non-yielding recovery diagnostic candidate",
        f"sourceCommit={subprocess.check_output(['git', 'rev-parse', 'HEAD'], cwd=ROOT, text=True).strip()}",
        "architecture=amd64",
        "kernelProfile=diagnostic-only",
        "kernelFlags=-DGXOS_NATIVE_SCHEDULER_SELFTEST_ACTIVE -DGXOS_SECURITY3F_SCHEDULED_NATIVE_ELF_GUEST_PROOF -DGXOS_SECURITY3G_TIMER_PREEMPTION_GUEST_PROOF -DGXOS_SECURITY3H3_UI_DIAGNOSTIC -DGXOS_SECURITY3H3R1_RECOVERY_DIAGNOSTIC",
        "preemptionEligibility=existing canonical scheduler-preemption-pilot identity only",
        "passes=64",
        "iterationsPerPass=8000000",
        "rflagsProbeIterationsPerPattern=200000000",
        "measuredRegionHostCalls=0",
        "recoveryRequestDeliveryBoundary=recovery_poll after measured region",
        "qemuMachine=pc,accel=tcg",
        "qemuCpu=max",
        "publicPreviewSecurityPolicy=not-selected-for-this-guest-proof-candidate",
        ""))
    (candidate / "ESP/build-identity.txt").write_text(build_identity)

    digest, count = tree(candidate / "ESP")
    fixture_source_hash, fixture_source_count = tree(FIXTURE_SOURCE)
    source_files = [ROOT / p for p in (
        "kernel/core/main.cpp", "kernel/core/desktop.cpp",
        "kernel/core/native_elf_baremetal.cpp",
        "sdk/samples/schedulerpreemptionpilot/workload.S")]
    source_hash = hashlib.sha256("\n".join(
        f"{p.relative_to(ROOT).as_posix()}\t{sha(p)}" for p in source_files
    ).encode()).hexdigest()
    manifest = {
        "version": 1,
        "sourceCommit": subprocess.check_output(
            ["git", "rev-parse", "HEAD"], cwd=ROOT, text=True).strip(),
        "sourceDirty": bool(subprocess.check_output(
            ["git", "status", "--porcelain"], cwd=ROOT)),
        "sourceSha256": source_hash,
        "fixtureSourceTreeSha256": fixture_source_hash,
        "fixtureSourceFileCount": fixture_source_count,
        "kernelSha256": sha(KERNEL_PROOF),
        "normalKernelSha256": sha(KERNEL_NORMAL),
        "fixtureSha256": sha(fixture),
        "varsSha256": sha(candidate / "vars.fd"),
        "bootloaderSha256": previous["bootloaderSha256"],
        "qemuSha256": sha(QEMU),
        "codeSha256": sha(CODE),
        "espTreeSha256": digest,
        "espFileCount": count,
        "proofFlags": [
            "GXOS_NATIVE_SCHEDULER_SELFTEST_ACTIVE",
            "GXOS_SECURITY3F_SCHEDULED_NATIVE_ELF_GUEST_PROOF",
            "GXOS_SECURITY3G_TIMER_PREEMPTION_GUEST_PROOF",
            "GXOS_SECURITY3H3_UI_DIAGNOSTIC",
            "GXOS_SECURITY3H3R1_RECOVERY_DIAGNOSTIC"],
        "fixtureIdentity": "com.guidexos.schedulerpreemptionpilot",
        "fixtureExecutionModel": "timer-preemption-pilot-v1",
        "fixedWorkBounds": {
            "passes": 64,
            "iterationsPerPass": 8000000,
            "rflagsLoops": 2,
            "rflagsIterationsPerLoop": 200000000,
            "hostCallsInsideMeasuredRegion": 0},
        "proofBuildLogSha256": sha(BASE / "proof-build-final.log"),
        "normalBuildLogSha256": sha(BASE / "normal-build-final.log"),
        "fixtureBuildLogSha256": sha(FIXTURE_BUILD_LOG),
        "sourceCandidate": str(SOURCE_CANDIDATE),
    }
    (BASE / "candidate-v3-manifest.json").write_text(
        json.dumps(manifest, indent=2) + "\n")
    print(json.dumps(manifest, indent=2))


if __name__ == "__main__":
    main()
