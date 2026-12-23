"""Stage a new candidate from an immutable, accepted Stellar Navigator payload."""
import argparse
import hashlib
import json
from pathlib import Path
import shutil
import subprocess
import sys

REPO = Path(__file__).resolve().parents[1]
BASE = Path(r"E:\bkup\artifacts\SN11R3_20261218\candidate-r1")
APP = "Apps/StellarNavigator"
ELF = APP + "/bin/amd64/stellarnavigator.elf"
MANIFEST = APP + "/app.json"
DATA = APP + "/Astronomy.Ephemeris/Data/ephemeris_de440s_chebyshev.sn4bin"
KERNEL_HASH = "759d03f90ec167f0245bd41acf35ca586ca63de3eac775cac60d1d1557421faf"
DATA_HASH = "d52b91573c29e6a4e5b6dc19c4af4d9747f6da2122f5b3aff4503684a96d2c0a"
BOOT_HASH = "07e5350656e93e28f30cda66bbb924aef7d3d7053498547b27cc469b88d21783"
BASE_SUMS_HASH = "5899ce826d5f4063d46c6550ce5565c63ac1fafb173e0d8c6f4045a178380bfb"
R4_BASE = Path(r"E:\bkup\artifacts\SN11R4_20261219\candidate-r5")
R4_SUMS_HASH = "ac51b315042087e12e5ee5cc96c37db9dd417389f793091ca551972fed6b251e"
R5_BASE = Path(r"E:\bkup\artifacts\SN11R5_20261219\candidate-r1")
R5_SUMS_HASH = "d733c5beaf9dd15950f90763fe35e5620c839c988a7b36b327a42dd0b50261fd"

def sha(path):
    h = hashlib.sha256()
    with path.open("rb") as f:
        for chunk in iter(lambda: f.read(1024 * 1024), b""):
            h.update(chunk)
    return h.hexdigest()

def write_json(path, data):
    path.write_text(json.dumps(data, indent=2) + "\n", encoding="utf-8")

def verify_sums(root, expected=None):
    sums = root / "SHA256SUMS.txt"
    if expected and sha(sums) != expected:
        raise ValueError("Unexpected baseline checksum list identity")
    entries = {}
    for line in sums.read_text(encoding="utf-8-sig").splitlines():
        digest, name = line.split("  ", 1)
        path = (root / name).resolve()
        if not path.is_relative_to(root.resolve()) or sha(path) != digest or name in entries:
            raise ValueError(f"Invalid checksum entry {name}")
        entries[name] = digest
    actual = {p.relative_to(root).as_posix() for p in root.rglob("*") if p.is_file()}
    if actual != set(entries) | {"SHA256SUMS.txt"}:
        raise ValueError("Checksum list does not cover the complete candidate")
    return len(entries)

def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--output", type=Path, required=True)
    parser.add_argument("--playback-r5", action="store_true")
    parser.add_argument("--projection-r6", action="store_true")
    args = parser.parse_args()
    out = args.output.resolve()
    if out.exists():
        raise SystemExit("Refusing to overwrite an existing candidate")
    milestone = "SN11R6" if args.projection_r6 else "SN11R5" if args.playback_r5 else "SN11R4"
    base, sums_hash = ((R5_BASE, R5_SUMS_HASH) if args.projection_r6 else
                      (R4_BASE, R4_SUMS_HASH) if args.playback_r5 else (BASE, BASE_SUMS_HASH))
    baseline_count = verify_sums(base, sums_hash)
    elf = REPO / ELF
    manifest = REPO / MANIFEST
    if (args.playback_r5 or args.projection_r6) and manifest.read_bytes() != (base / "esp" / MANIFEST).read_bytes():
        raise SystemExit("Unexpected application manifest change")
    if sha(REPO / DATA) != DATA_HASH:
        raise SystemExit("Unexpected DE440s resource")
    out.mkdir(parents=True)
    esp = out / "esp"
    shutil.copytree(base / "esp", esp)
    shutil.copy2(elf, esp / ELF)
    shutil.copy2(manifest, esp / MANIFEST)
    source = out / "source-manifests"
    source.mkdir()
    files = [{"path": p.relative_to(esp).as_posix(), "size": p.stat().st_size, "sha256": sha(p)}
             for p in sorted(esp.rglob("*")) if p.is_file()]
    write_json(source / "full-tree-manifest.json", {"files": files})
    write_json(source / "candidate-manifest-input.json", {
        "candidate": f"{milestone}/{out.name}", "stagedEsp": str(esp),
    })
    staged = []
    for name, relative, expected in [
        ("proof-kernel", "kernel.elf", KERNEL_HASH),
        ("native-package", ELF, sha(elf)),
        ("manifest", MANIFEST, sha(manifest)),
        ("DE440s-data", DATA, DATA_HASH),
        ("UEFI-bootloader", "EFI/BOOT/BOOTX64.EFI", BOOT_HASH),
    ]:
        path = esp / relative
        if sha(path) != expected:
            raise ValueError(f"Unexpected staged payload {relative}")
        staged.append({"name": name, "path": str(path), "sizeBytes": path.stat().st_size, "sha256": expected})
    write_json(out / "candidate-verification.json", {
        "schemaVersion": 1, "passed": True, "stagedEsp": str(esp), "stagedInputs": staged,
        "fullTreeManifest": str(source / "full-tree-manifest.json"),
    })
    old_report = json.loads((base / "media-build/stellar-navigator-sn10r8-verification.json").read_text(encoding="utf-8-sig"))
    original = old_report["sourceOriginalGpt"]
    command = [
        sys.executable, str(REPO / "scripts/prepare-stellar-navigator-sn10-mbr-media.py"),
        "--source-esp", str(esp), "--candidate-manifest", str(source / "candidate-manifest-input.json"),
        "--full-tree-manifest", str(source / "full-tree-manifest.json"),
        "--original-gpt-image", original["path"], "--expected-original-gpt-sha256", original["sha256Before"],
        "--expected-kernel-sha256", KERNEL_HASH, "--expected-native-elf-sha256", sha(elf),
        "--expected-manifest-sha256", sha(manifest), "--output-dir", str(out / "media-build"),
    ]
    with (out / "media-build.log").open("w", encoding="utf-8") as log:
        subprocess.run(command, stdout=log, stderr=subprocess.STDOUT, check=True)
    report = json.loads((out / "media-build/stellar-navigator-sn10r8-verification.json").read_text(encoding="utf-8"))
    if not report["passed"] or sha(Path(report["imagePath"])) != report["imageSha256"]:
        raise ValueError("Raw disk verification failed")
    handoff = "run-stellar-navigator-sn11r6.ps1" if args.projection_r6 else "run-stellar-navigator-sn11r4.ps1"
    shutil.copy2(REPO / "scripts" / handoff, out / "run-acceptance.ps1")
    write_json(out / "integrity-report.json", {
        "passed": True, "milestone": milestone, "candidate": out.name,
        "baselineChecksumEntries": baseline_count, "espFiles": len(files),
        "stagedInputs": staged, "diskSha256": report["imageSha256"],
        "diskBytes": report["imageBytes"], "nativeElfSha256": sha(elf),
        "manifestSha256": sha(manifest), "datasetSha256": DATA_HASH,
    })
    sums = []
    for p in sorted(out.rglob("*")):
        if p.is_file():
            sums.append(f"{sha(p)}  {p.relative_to(out).as_posix()}")
    (out / "SHA256SUMS.txt").write_text("\n".join(sums) + "\n", encoding="utf-8")
    print(f"Verified {verify_sums(out)} candidate files at {out}")

if __name__ == "__main__":
    main()
