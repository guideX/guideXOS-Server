"""Build an immutable SN11R7 candidate from the accepted SN11R6 payload."""
import argparse
import hashlib
import json
from pathlib import Path
import re
import shutil
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[1]
BASE = Path(r"E:\bkup\artifacts\SN11R6_20261222\candidate-r3")
BASE_SUMS = "7592f750524d697d35fb2e8d72811b0a1d93f795374175353c5f77bc1b110070"
KERNEL = "759d03f90ec167f0245bd41acf35ca586ca63de3eac775cac60d1d1557421faf"
BOOT = "07e5350656e93e28f30cda66bbb924aef7d3d7053498547b27cc469b88d21783"
DATA_HASH = "d52b91573c29e6a4e5b6dc19c4af4d9747f6da2122f5b3aff4503684a96d2c0a"
LSK_HASH = "678e32bdb5a744117a467cd9601cd6b373f0e9bc9bbde1371d5eee39600a039b"
APP = Path("Apps/StellarNavigator")
ELF = APP / "bin/amd64/stellarnavigator.elf"
MANIFEST = APP / "app.json"
DATA = APP / "Astronomy.Ephemeris/Data/ephemeris_de440s_chebyshev.sn4bin"
CALENDAR = ROOT / "sdk/samples/stellarnavigator/data"


def sha(path):
    h = hashlib.sha256()
    with path.open("rb") as f:
        for part in iter(lambda: f.read(1024 * 1024), b""):
            h.update(part)
    return h.hexdigest()


def write(path, value):
    path.write_text(json.dumps(value, indent=2) + "\n", encoding="utf-8")


def verify(root, pinned=None):
    if pinned and sha(root / "SHA256SUMS.txt") != pinned:
        raise ValueError("Unexpected baseline checksum manifest")
    entries = {}
    for line in (root / "SHA256SUMS.txt").read_text(encoding="utf-8-sig").splitlines():
        digest, name = line.split("  ", 1)
        path = (root / name).resolve()
        if not path.is_relative_to(root.resolve()) or name in entries or sha(path) != digest:
            raise ValueError(f"Invalid checksum entry: {name}")
        entries[name] = digest
    actual = {p.relative_to(root).as_posix() for p in root.rglob("*") if p.is_file()}
    if actual != set(entries) | {"SHA256SUMS.txt"}:
        raise ValueError("Incomplete checksum coverage")
    return len(entries)


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--output", type=Path, required=True)
    parser.add_argument("--native-tests", type=Path, required=True)
    parser.add_argument("--hosted-tests", type=Path, required=True)
    parser.add_argument("--runner-self-test", type=Path, required=True)
    args = parser.parse_args()
    out = args.output.resolve()
    if out.exists():
        raise SystemExit("Refusing to overwrite an existing candidate")
    baseline_count = verify(BASE, BASE_SUMS)
    for path, expected in [(ROOT / DATA, DATA_HASH), (CALENDAR / "naif0012.tls", LSK_HASH),
                           (BASE / "esp/kernel.elf", KERNEL),
                           (BASE / "esp/EFI/BOOT/BOOTX64.EFI", BOOT)]:
        if sha(path) != expected:
            raise ValueError(f"Unexpected input identity: {path}")
    if (ROOT / MANIFEST).read_bytes() != (BASE / "esp" / MANIFEST).read_bytes():
        raise ValueError("Unexpected application manifest change")
    validation = json.loads((CALENDAR / "calendar_validation.json").read_text(encoding="utf-8"))
    if not validation["passed"]:
        raise ValueError("Independent calendar validation has not passed")
    native_text=args.native_tests.read_text(encoding="utf-8-sig")
    hosted_text=args.hosted_tests.read_text(encoding="utf-8-sig")
    native_match=re.search(r"Native explorer and ephemeris tests: (\d+) passed, 0 failed",native_text)
    hosted_match=re.search(r"Passed!\s+- Failed:\s*0,\s*Passed:\s*(\d+),\s*Skipped:\s*0,\s*Total:\s*(\d+)",hosted_text)
    runner=json.loads(args.runner_self_test.read_text(encoding="utf-8-sig"))
    if not native_match or int(native_match.group(1))<227 or native_text.count("CALENDAR_COMPARE|")!=8:
        raise ValueError("Native test evidence is incomplete or failed")
    if not hosted_match or hosted_match.group(1)!=hosted_match.group(2) or int(hosted_match.group(1))!=323:
        raise ValueError("Hosted Release evidence is incomplete or failed")
    if (runner.get("classification")!="PASS" or runner.get("qemuLaunched") is not False or
            runner.get("qacReservationRequested") is not False or
            not runner.get("checks",{}).get("calendarContract",{}).get("passed")):
        raise ValueError("Runner offline self-test evidence is incomplete or failed")
    out.mkdir(parents=True)
    esp = out / "esp"
    shutil.copytree(BASE / "esp", esp)
    shutil.copy2(ROOT / ELF, esp / ELF)
    source = out / "source-manifests"
    source.mkdir()
    files = [{"path": p.relative_to(esp).as_posix(), "size": p.stat().st_size, "sha256": sha(p)}
             for p in sorted(esp.rglob("*")) if p.is_file()]
    write(source / "full-tree-manifest.json", {"files": files})
    write(source / "candidate-manifest-input.json", {"candidate": f"SN11R7/{out.name}", "stagedEsp": str(esp)})
    staged = []
    for name, relative in [("proof-kernel", Path("kernel.elf")), ("native-package", ELF),
                           ("manifest", MANIFEST), ("DE440s-data", DATA),
                           ("UEFI-bootloader", Path("EFI/BOOT/BOOTX64.EFI"))]:
        path = esp / relative
        staged.append(dict(name=name, path=str(path), sizeBytes=path.stat().st_size, sha256=sha(path)))
    write(out / "candidate-verification.json", dict(schemaVersion=1, passed=True, stagedEsp=str(esp),
          stagedInputs=staged, fullTreeManifest=str(source / "full-tree-manifest.json")))
    refs = out / "reference-data"
    refs.mkdir()
    for name in ("naif0012.tls", "calendar_reference.json", "calendar_validation.json"):
        shutil.copy2(CALENDAR / name, refs / name)
    original = json.loads((BASE / "media-build/stellar-navigator-sn10r8-verification.json")
                          .read_text(encoding="utf-8-sig"))["sourceOriginalGpt"]
    command = [sys.executable, str(ROOT / "scripts/prepare-stellar-navigator-sn10-mbr-media.py"),
               "--source-esp", str(esp), "--candidate-manifest", str(source / "candidate-manifest-input.json"),
               "--full-tree-manifest", str(source / "full-tree-manifest.json"),
               "--original-gpt-image", original["path"], "--expected-original-gpt-sha256", original["sha256Before"],
               "--expected-kernel-sha256", KERNEL, "--expected-native-elf-sha256", sha(ROOT / ELF),
               "--expected-manifest-sha256", sha(ROOT / MANIFEST), "--output-dir", str(out / "media-build")]
    with (out / "media-build.log").open("w", encoding="utf-8") as log:
        subprocess.run(command, stdout=log, stderr=subprocess.STDOUT, check=True)
    disk = json.loads((out / "media-build/stellar-navigator-sn10r8-verification.json")
                      .read_text(encoding="utf-8-sig"))
    if not disk["passed"] or sha(Path(disk["imagePath"])) != disk["imageSha256"]:
        raise ValueError("Disk verification failed")
    shutil.copy2(ROOT / "scripts/run-stellar-navigator-sn11r7.ps1", out / "run-acceptance.ps1")
    qualification=out / "qualification"
    qualification.mkdir()
    shutil.copy2(args.native_tests,qualification / "native-tests.log")
    shutil.copy2(args.hosted_tests,qualification / "hosted-release-tests.log")
    shutil.copy2(args.runner_self_test,qualification / "runner-self-test.json")
    head=subprocess.check_output(["git","rev-parse","HEAD"],cwd=ROOT,text=True).strip()
    write(qualification / "qualification-report.json",dict(
        passed=True,outcome="SN11R7_CALENDAR_NAVIGATION_HOST_ACCEPTED",sourceHead=head,
        nativeTests=int(native_match.group(1)),hostedReleaseTests=int(hosted_match.group(1)),
        independentCspiceCases=len(validation["comparisons"]),
        maximumConversionErrorSeconds=max(x["absoluteErrorSeconds"] for x in validation["comparisons"]),
        conversionToleranceSeconds=validation["toleranceSeconds"],
        qacReservationRequested=False,qemuLaunched=False,
        authenticGuestAcceptance="deferred to SN11R7R1",
        warnings=[
            "Hosted Release emitted existing xUnit2002 at EphemerisTests.cs:51 for Assert.NotNull on a value-type tuple.",
            "One offline runner self-test attempt reached its bounded five-second lifecycle-marker timeout. An immediate retry passed. No QAC reservation or QEMU launch occurred."
        ]))
    write(out / "integrity-report.json", dict(passed=True, milestone="SN11R7", candidate=out.name,
          baselineChecksumEntries=baseline_count, espFiles=len(files), stagedInputs=staged,
          diskSha256=disk["imageSha256"], diskBytes=disk["imageBytes"], nativeElfSha256=sha(ROOT / ELF),
          manifestSha256=sha(ROOT / MANIFEST), datasetSha256=DATA_HASH, leapKernelSha256=LSK_HASH,
          qualificationReportSha256=sha(qualification / "qualification-report.json"),sourceHead=head))
    sums = [f"{sha(p)}  {p.relative_to(out).as_posix()}" for p in sorted(out.rglob("*")) if p.is_file()]
    (out / "SHA256SUMS.txt").write_text("\n".join(sums) + "\n", encoding="utf-8")
    print(f"Verified {verify(out)} candidate entries at {out}")


if __name__ == "__main__":
    main()
