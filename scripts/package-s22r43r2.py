"""Package verified clean-source build receipts into a diagnostic ISO."""
import argparse
import hashlib
import json
from pathlib import Path
import shutil
import subprocess
import sys

def record(path, name):
    with path.open("rb") as f:
        digest = hashlib.file_digest(f, "sha256").hexdigest()
    return {"path": name, "size": path.stat().st_size, "sha256": digest}

def main():
    parser = argparse.ArgumentParser()
    for name in ("default-esp", "diagnostic-esp", "source", "output"):
        parser.add_argument("--"+name, required=True, type=Path)
    parser.add_argument("--commit", required=True)
    args = parser.parse_args()
    out = args.output
    out.mkdir(parents=True, exist_ok=False)
    for kind, esp in (("default", args.default_esp), ("diagnostic", args.diagnostic_esp)):
        receipt = (esp/"build-identity.txt").read_text()
        fields = dict(line.split("=", 1) for line in receipt.splitlines() if "=" in line)
        if (fields.get("sourceCommit") != args.commit or fields.get("buildStatus") != "success"
                or fields.get("sourceWorktreeCleanAtBuildStart") != "true"):
            raise ValueError(kind+" build receipt does not establish clean source")
        flags = fields.get("kernelProfileFlags", "")
        if ("GXOS_ENABLE_S22R43R2_SECURITY_DIAGNOSTIC" in flags) != (kind == "diagnostic"):
            raise ValueError(kind+" security profile mismatch")
        if ("GXOS_ENABLE_S22R43_TALLY_COUNTER" in flags) != (kind == "diagnostic"):
            raise ValueError(kind+" profile mismatch")
        for name, target in (("EFI/BOOT/BOOTX64.EFI", "BOOTX64.EFI"),
                             ("kernel.elf", "kernel.elf"), ("build-identity.txt", "build-identity.txt")):
            shutil.copyfile(esp/name, out/(kind+"-"+target))
        (out/(kind+"-build-id.txt")).write_text(fields["buildId"]+"\n")
    esp = args.diagnostic_esp
    files = [record(p, p.relative_to(esp).as_posix())
             for p in sorted(esp.rglob("*")) if p.is_file()]
    expected = out/"diagnostic-esp-expected.json"
    expected.write_text(json.dumps({"files": files}, indent=2)+"\n")
    fat = out/"diagnostic-UEFI.img"
    subprocess.run([sys.executable, str(args.source/"tools/release_esp.py"), "create",
        "--source", str(esp), "--image", str(fat), "--size", "134217728",
        "--expected", str(expected), "--report", str(out/"diagnostic-fat-report.json"),
        "--volume-id", "53435243"], check=True)
    readme = out/"diagnostic-readme.txt"
    readme.write_text("guideXOS Server S22R43R2 diagnostic\nF11 launches Tally Counter. "
                      "+/- count, R resets, Q closes, F faults, S tests security.\n")
    expected_iso = out/"diagnostic-iso-expected.json"
    expected_iso.write_text(json.dumps({"files": [record(readme, "README.TXT")],
        "bootImage": dict(record(fat, "UEFI_BOOT.IMG"), sectorCount=0)}, indent=2)+"\n")
    iso = out/"S22R43R2-SECURITY-NOT-PUBLIC.iso"
    tool = [sys.executable, str(args.source/"tools/release_iso.py")]
    subprocess.run(tool+["create", "--boot-image", str(fat), "--readme", str(readme),
        "--output", str(iso), "--expected", str(expected_iso),
        "--report", str(out/"diagnostic-iso-report.json"), "--volume-id", "GUIDEXOS"], check=True)
    subprocess.run(tool+["verify", "--iso", str(iso), "--expected", str(expected_iso),
        "--report", str(out/"diagnostic-iso-verify.json")], check=True)
    print(json.dumps(record(iso, iso.name)))

if __name__ == "__main__":
    main()
