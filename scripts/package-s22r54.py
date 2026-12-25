"""Package the S22R54 protected Notepad AppManager qualification ISO."""
import argparse
import hashlib
import json
from pathlib import Path
import shutil
import subprocess
import sys

NOTEPAD_BYTES = 8789
NOTEPAD_SHA256 = "a49a328b406812e5e2fb7f75bb66eaca6bd6cb5e0aac231e769c52069edc6afd"
NOTEPAD_ENTRY = "Protected Notepad (QA)"
NOTEPAD_ID = "com.guidexos.notepad"


def digest(path: Path) -> str:
    with path.open("rb") as stream:
        return hashlib.file_digest(stream, "sha256").hexdigest()


def record(path: Path, name: str) -> dict:
    return {"path": name, "size": path.stat().st_size, "sha256": digest(path)}


def read_receipt(esp: Path, kind: str, commit: str) -> dict:
    receipt = (esp / "build-identity.txt").read_text(encoding="utf-8")
    fields = dict(line.split("=", 1) for line in receipt.splitlines() if "=" in line)
    if fields.get("sourceCommit") != commit or fields.get("buildStatus") != "success":
        raise ValueError(f"{kind} receipt does not identify successful source commit {commit}")
    if fields.get("sourceWorktreeCleanAtBuildStart") != "true":
        raise ValueError(f"{kind} receipt was not built from a clean source worktree")
    flags = fields.get("kernelProfileFlags", "")
    notepad_flag = "-DGXOS_S22R51_NOTEPAD" in flags.split()
    qualification_flag = "-DGXOS_S22R51_NOTEPAD_QUALIFICATION" in flags.split()
    if kind == "default" and (notepad_flag or qualification_flag):
        raise ValueError("default build unexpectedly enables protected Notepad")
    if kind == "diagnostic" and not (notepad_flag and qualification_flag):
        raise ValueError("diagnostic build is missing the protected Notepad qualification flags")
    return fields


def main() -> None:
    parser = argparse.ArgumentParser()
    parser.add_argument("--default-esp", required=True, type=Path)
    parser.add_argument("--diagnostic-esp", required=True, type=Path)
    parser.add_argument("--notepad-elf", required=True, type=Path)
    parser.add_argument("--staged-notepad-elf", required=True, type=Path)
    parser.add_argument("--source", required=True, type=Path)
    parser.add_argument("--output", required=True, type=Path)
    parser.add_argument("--commit", required=True)
    args = parser.parse_args()

    output = args.output.resolve()
    output.mkdir(parents=True, exist_ok=False)
    default_esp = args.default_esp.resolve()
    diagnostic_esp = args.diagnostic_esp.resolve()
    notepad_elf = args.notepad_elf.resolve()
    staged_elf = args.staged_notepad_elf.resolve()
    default_receipt = read_receipt(default_esp, "default", args.commit)
    diagnostic_receipt = read_receipt(diagnostic_esp, "diagnostic", args.commit)

    if (notepad_elf.stat().st_size != NOTEPAD_BYTES or digest(notepad_elf) != NOTEPAD_SHA256 or
            staged_elf.stat().st_size != NOTEPAD_BYTES or digest(staged_elf) != NOTEPAD_SHA256):
        raise ValueError("the source and staged Notepad ELF must match the pinned qualified image")

    for kind, esp, fields in (("default", default_esp, default_receipt),
                              ("diagnostic", diagnostic_esp, diagnostic_receipt)):
        for name, target in (("EFI/BOOT/BOOTX64.EFI", "BOOTX64.EFI"),
                             ("kernel.elf", "kernel.elf"),
                             ("build-identity.txt", "build-identity.txt")):
            shutil.copyfile(esp / name, output / f"{kind}-{target}")
        (output / f"{kind}-build-id.txt").write_text(fields["buildId"] + "\n", encoding="utf-8")

    shutil.copyfile(notepad_elf, output / "APP.ELF")
    readme = output / "qualification-readme.txt"
    readme.write_text(
        "guideXOS Server S22R54 protected Notepad AppManager qualification\n"
        f"Open Start > All Programs > {NOTEPAD_ENTRY} to launch the protected app.\n"
        "The existing Notepad entry remains the production default.\n",
        encoding="utf-8",
    )

    fat = output / "diagnostic-UEFI.img"
    fat_expected = output / "diagnostic-esp-expected.json"
    files = [record(path, path.relative_to(diagnostic_esp).as_posix())
             for path in sorted(diagnostic_esp.rglob("*")) if path.is_file()]
    fat_expected.write_text(json.dumps({"files": files}, indent=2) + "\n", encoding="utf-8")
    subprocess.run([sys.executable, str(args.source / "tools/release_esp.py"), "create",
        "--source", str(diagnostic_esp), "--image", str(fat), "--size", "134217728",
        "--expected", str(fat_expected), "--report", str(output / "diagnostic-fat-report.json"),
        "--volume-id", "53435243"], check=True)

    iso_expected = output / "diagnostic-iso-expected.json"
    iso_expected.write_text(json.dumps({
        "files": [record(readme, "README.TXT")],
        "bootImage": dict(record(fat, "UEFI_BOOT.IMG"), sectorCount=0),
    }, indent=2) + "\n", encoding="utf-8")
    iso = output / "S22R54-PROTECTED-NOTEPAD-APPMANAGER-QUALIFICATION.iso"
    iso_report = output / "diagnostic-iso-report.json"
    iso_verify = output / "diagnostic-iso-verify.json"
    tool = [sys.executable, str(args.source / "tools/release_iso.py")]
    subprocess.run(tool + ["create", "--boot-image", str(fat), "--readme", str(readme),
        "--output", str(iso), "--expected", str(iso_expected), "--report", str(iso_report),
        "--volume-id", "GUIDEXOS"], check=True)
    subprocess.run(tool + ["verify", "--iso", str(iso), "--expected", str(iso_expected),
        "--report", str(iso_verify)], check=True)

    provenance = {
        "sourceCommit": args.commit,
        "defaultBuildId": default_receipt["buildId"],
        "diagnosticBuildId": diagnostic_receipt["buildId"],
        "protectedNotepad": {"entry": NOTEPAD_ENTRY, "identity": NOTEPAD_ID,
            "bytes": NOTEPAD_BYTES, "sha256": NOTEPAD_SHA256,
            "source": str(notepad_elf), "stagedCopy": str(staged_elf),
            "buildRecipe": "python tests/fixtures/s22r51/build.py <output-directory>",
            "buildManifest": "tests/fixtures/s22r51/manifest.json",
            "manifestSha256": digest(args.source / "tests/fixtures/s22r51/manifest.json")},
        "iso": record(iso, iso.name),
        "bootloader": record(diagnostic_esp / "EFI/BOOT/BOOTX64.EFI", "EFI/BOOT/BOOTX64.EFI"),
        "kernel": record(diagnostic_esp / "kernel.elf", "kernel.elf"),
        "ramdisk": record(diagnostic_esp / "ramdisk.img", "ramdisk.img"),
    }
    (output / "S22R54-build-provenance.json").write_text(
        json.dumps(provenance, indent=2) + "\n", encoding="utf-8")
    inventory = [record(path, path.relative_to(output).as_posix())
                 for path in sorted(output.rglob("*")) if path.is_file()]
    (output / "SHA256-INVENTORY.json").write_text(
        json.dumps({"entries": inventory}, indent=2) + "\n", encoding="utf-8")
    print(json.dumps(provenance, indent=2))


if __name__ == "__main__":
    main()
