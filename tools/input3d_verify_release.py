#!/usr/bin/env python3
"""Read-only release ISO verification. This module never launches a process."""
import argparse
import json
import re
import shutil
import tempfile
from pathlib import Path

import release_esp
import release_iso


def verify_release(iso: Path, manifest: Path) -> dict:
    if not iso.is_file() or not manifest.is_file():
        raise ValueError("ISO and build manifest must exist")
    data = json.loads(manifest.read_text(encoding="utf-8-sig"))
    if data["schemaVersion"] != 1 or data["artifactType"] != "bootable-uefi-iso":
        raise ValueError("unsupported build manifest")
    if data["isoFilename"] != iso.name or data["isoByteSize"] != iso.stat().st_size:
        raise ValueError("ISO filename or size mismatch")
    if release_iso.sha256_file(iso) != data["sha256"].lower():
        raise ValueError("ISO SHA-256 mismatch")
    if not re.fullmatch(r"[0-9a-fA-F]{40}", data["sourceGitCommit"]):
        raise ValueError("missing or invalid source revision")
    flags = data["diagnosticCompileFlags"].split(";")
    mode = data["diagnosticMode"]
    if mode == "standard":
        if flags != ["none"] or data["pciAudioStartupBypass"]:
            raise ValueError("inconsistent standard build flags")
    elif mode.startswith("INPUT3D hardware diagnostics"):
        expected_flags = ["GXOS_INPUT3D_DIAGNOSTICS=1"]
        if data["pciAudioStartupBypass"]:
            expected_flags.append("GXOS_INPUT3D_SKIP_PCI_AUDIO=1")
        if flags != expected_flags:
            raise ValueError("inconsistent diagnostic flags")
    elif mode == "INPUT3D R17R11 restricted NIC requester admission":
        expected_flags = ["GXOS_INPUT3D_DIAGNOSTICS=1",
                          "GXOS_INPUT3D_SKIP_PCI_AUDIO=1",
                          "GXOS_INPUT3D_R17R11_NIC_RESTRICTED=1"]
        expected_operations = ["controller-reset", "bus-master-enable",
                               "descriptor-programming", "rx-tx-activation",
                               "interrupt-activation", "network-transmit"]
        if flags != expected_flags or not data["pciAudioStartupBypass"]:
            raise ValueError("inconsistent R17R11 diagnostic flags")
        if (data.get("requesterPolicyId") != "INPUT3D-R17R11-RESTRICTED-DENY-ALL-NIC" or
                data.get("requesterPolicyVersion") != 1 or
                data.get("restrictedRequesterOperations") != expected_operations or
                not re.fullmatch(r"[0-9a-fA-F]{64}", data.get("requesterPolicySha256", ""))):
            raise ValueError("incomplete or unauthenticated R17R11 requester policy")
        policy_records = [item for item in data["inputFiles"]
                          if item.get("path", "").replace("\\", "/") == "ESP/requester-policy.txt"]
        if (len(policy_records) != 1 or
                policy_records[0]["sha256"].lower() != data["requesterPolicySha256"].lower()):
            raise ValueError("R17R11 requester policy file hash mismatch")
    else:
        raise ValueError("unknown diagnostic configuration")
    if any("VTD_VIRTUAL_TEST=1" in flag for flag in flags):
        raise ValueError("experimental VT-d programming is forbidden")
    image = data["efiImage"]
    recorded = data["isoVerification"]
    if image["isoPath"] != "UEFI_BOOT.IMG" or image["fatType"] != "FAT32":
        raise ValueError("unsupported boot image")
    files = []
    seen = set()
    for item in data["inputFiles"]:
        path = item["path"].replace("\\", "/")
        if not path.startswith("ESP/"):
            raise ValueError("input outside ESP")
        path = release_esp.normalize_relative(path[4:])
        if path.lower() in seen:
            raise ValueError("duplicate ESP path")
        seen.add(path.lower())
        size, digest = int(item["size"]), item["sha256"].lower()
        if size <= 0 or not re.fullmatch(r"[0-9a-f]{64}", digest):
            raise ValueError("invalid embedded file metadata")
        files.append({"path": path, "size": size, "sha256": digest})
    by_path = {item["path"]: item for item in files}
    for path in ("EFI/BOOT/BOOTX64.EFI", "kernel.elf", "ramdisk.img"):
        if path not in by_path:
            raise ValueError("required payload missing: " + path)
    required = {x["path"].replace("\\", "/"): x for x in data["requiredInputFiles"]}
    for path in ("EFI/BOOT/BOOTX64.EFI", "kernel.elf", "ramdisk.img"):
        item = required["ESP/" + path]
        if (item["size"], item["sha256"].lower()) != (by_path[path]["size"], by_path[path]["sha256"]):
            raise ValueError("inconsistent required payload: " + path)
    expected = {
        "files": [{k: x[k] for k in ("path", "size", "sha256")} for x in recorded["files"]],
        "bootImage": {"path": image["isoPath"], "size": image["byteSize"],
                      "sha256": image["sha256"], "sectorCount": recorded["bootImageSectorCount512"]}
    }
    if [x["path"] for x in expected["files"]] != ["README.TXT"]:
        raise ValueError("unexpected ISO file list")
    with tempfile.TemporaryDirectory(prefix="gxos-static-") as temp:
        root = Path(temp)
        expected_path = root / "expected.json"
        expected_path.write_text(json.dumps(expected), encoding="utf-8")
        result = release_iso.verify(iso, expected_path, root / "iso-report.json")
        fat = root / "boot.img"
        with iso.open("rb") as source, fat.open("wb") as dest:
            source.seek(result["bootImageLba"] * 2048)
            remaining = result["bootImageBytes"]
            while remaining:
                block = source.read(min(1024 * 1024, remaining))
                if not block:
                    raise ValueError("short boot image")
                dest.write(block)
                remaining -= len(block)
        release_esp.verify_image(fat, files)
        if "build-identity.txt" in by_path:
            _, fat_type = release_esp.load_pyfatfs()
            fs = release_esp.open_fat(fat_type, fat, read_only=True)
            try:
                with fs.openbin("/build-identity.txt", "r") as stream:
                    identity = dict(line.split("=", 1) for line in
                                    stream.read().decode("utf-8-sig").splitlines() if "=" in line)
                if identity.get("sourceGitCommit", "").lower() != data["sourceGitCommit"].lower():
                    raise ValueError("embedded source revision mismatch")
                for key, path in (("kernelSha256", "kernel.elf"),
                                  ("bootloaderSha256", "EFI/BOOT/BOOTX64.EFI")):
                    if identity.get(key, "").lower() != by_path[path]["sha256"]:
                        raise ValueError("embedded identity mismatch: " + key)
                if mode != "standard" and identity.get("input3dCompileFlags") != data["diagnosticCompileFlags"]:
                    raise ValueError("embedded diagnostic flags mismatch")
                if mode == "INPUT3D R17R11 restricted NIC requester admission":
                    if (identity.get("requesterPolicyId") != data["requesterPolicyId"] or
                            identity.get("requesterPolicyVersion") != str(data["requesterPolicyVersion"]) or
                            identity.get("requesterPolicySha256", "").lower() !=
                            data["requesterPolicySha256"].lower()):
                        raise ValueError("embedded requester policy identity mismatch")
                if data.get("r17r2RamQualification") and identity.get("qualificationCompileFlag") != "GXOS_INPUT3D_R17R2_RAM_QUALIFICATION=1":
                    raise ValueError("embedded RAM qualification flag mismatch")
            finally:
                fs.close()
        else:
            raise ValueError("embedded build identity missing")
    return {"iso": str(iso), "bytes": iso.stat().st_size, "sha256": data["sha256"],
            "sourceGitCommit": data["sourceGitCommit"], "embeddedFiles": len(files),
            "uefi": result["uefiPlatformId"], "fat": "FAT32", "flags": flags,
            "guestLaunch": "none"}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--iso", required=True, type=Path)
    parser.add_argument("--manifest", required=True, type=Path)
    args = parser.parse_args()
    try:
        print(json.dumps(verify_release(args.iso.resolve(), args.manifest.resolve()), indent=2))
    except (OSError, ValueError, KeyError, TypeError, RuntimeError) as exc:
        parser.exit(1, f"static verification failed: {exc}\n")


if __name__ == "__main__":
    main()
