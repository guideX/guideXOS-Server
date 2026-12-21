"""Verify the pinned Viewer delivery and managed guest evidence."""
import argparse
import hashlib
import json
from pathlib import Path
import re
from PIL import Image, ImageChops
from pyfatfs.PyFatFS import PyFatFS


def sha(path):
    with path.open("rb") as stream:
        return hashlib.file_digest(stream, "sha256").hexdigest()


def receipt(path):
    return dict(line.split("=", 1) for line in path.read_text().splitlines() if "=" in line)


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("root", type=Path)
    args = parser.parse_args()
    root = args.root
    image = root / "image"
    iso = image / "S22R45-VIEWER-NOT-PUBLIC.iso"
    digest = sha(iso)
    builds = {}
    for kind in ("default", "diagnostic"):
        r = receipt(image / (kind + "-build-identity.txt"))
        assert r["buildStatus"] == "success" and r["sourceWorktreeCleanAtBuildStart"] == "true"
        assert r["sourceCommit"] == "dd4603fd6c5584f2287dbbb60fbc349479ba396d"
        flags = r["kernelProfileFlags"]
        if kind == "default":
            assert flags == "-DGXOS_PUBLIC_PREVIEW_SECURITY_PROFILE"
        else:
            assert "GXOS_S22R45_VIEWER_QUALIFICATION" in flags
            assert "GXOS_ENABLE_S22R43_TALLY_COUNTER" not in flags
        for file, key in (("kernel.elf", "artifact.kernel.sha256"), ("BOOTX64.EFI", "artifact.bootloader.sha256")):
            assert sha(image / (kind + "-" + file)) == r[key]
        builds[kind] = {"source": r["sourceCommit"], "flags": flags,
                        "kernelSha256": r["artifact.kernel.sha256"],
                        "loaderSha256": r["artifact.bootloader.sha256"]}
    iso_report = json.loads((image / "diagnostic-iso-report.json").read_text())
    with iso.open("rb") as stream:
        stream.seek(iso_report["bootImageLba"] * 2048)
        h = hashlib.sha256()
        remaining = iso_report["bootImageBytes"]
        while remaining:
            data = stream.read(min(remaining, 1048576))
            assert data
            h.update(data)
            remaining -= len(data)
    assert h.hexdigest() == iso_report["bootImageSha256"] == sha(image / "diagnostic-UEFI.img")
    fat = PyFatFS(str(image / "diagnostic-UEFI.img"), read_only=True)
    try:
        files = json.loads((image / "diagnostic-fat-report.json").read_text())["files"]
        for f in files:
            data = fat.readbytes("/" + f["path"])
            assert len(data) == f["size"] and hashlib.sha256(data).hexdigest() == f["sha256"]
        import tempfile
        with tempfile.TemporaryDirectory() as tmp:
            ramdisk = Path(tmp) / "ramdisk.img"
            ramdisk.write_bytes(fat.readbytes("/ramdisk.img"))
            fs = PyFatFS(str(ramdisk), read_only=True)
            try:
                elf = fs.readbytes("/Diagnostics/APP.ELF")
                assert hashlib.sha256(elf).hexdigest() == "5523c8dfed4d31b439fb2f8aa575febca13d3a1ad3a8142e2ee9ef042172e5a6"
            finally:
                fs.close()
    finally:
        fat.close()
    report = {"status": "PASS", "isoSha256": digest, "builds": builds,
              "fatFilesVerified": len(files), "profiles": {}}
    for profile in ("fxsave", "xsave"):
        folder = root / (profile + "-v3")
        summary = json.loads((folder / "summary.json").read_text())
        assert summary["isoSha256"] == digest and summary["outcome"] == "SCENARIOS_COMPLETED"
        assert summary["reservationReleased"] and summary["qacExitCode"] == 0
        assert summary["sourceDataUnchanged"] and summary["liveChildIdentity"]
        assert not summary.get("legacyEvidenceGap")
        assert all(summary["gates"].get(k) for k in ("movementAndCrossOwner", "viewerLifecycle",
                                                   "viewerBaselineCycles", "legacyFocus"))
        serial = (folder / "serial.log").read_text(errors="replace")
        assert "xstate-format=" + profile.upper() in serial
        assert "[S22R45] viewer-grant-and-buffer-denials=FAIL" not in serial
        assert serial.count("[S22R45] viewer-grant-and-buffer-denials=PASS CPL=3") >= 8
        assert serial.count("[S22R42] launch=authorized") >= 8
        assert "[S22R42] cross-owner-denied=PASS" in serial
        assert "[S22R42] input-event=mouse owner=0x00524200" in serial
        assert "[S22R42] input-event=keyboard owner=0x00524202" in serial
        assert re.search(r"\[USER-FAULT\] task=0x00524202 .*CS=0x0000000000000023", serial)
        assert "[S22R42] window-close=PASS" in serial
        assert "[S22R43R2-ACCOUNT] baseline-restored=FAIL" not in serial
        assert serial.count("[S22R43R2-ACCOUNT] baseline-restored=PASS") >= 6
        assert "[KERNEL-HEARTBEAT]" in serial and "source=PIT_IRQ0" in serial and "[desktop]" in serial
        accounts = []
        baseline = None
        for label, fields in re.findall(r"\[S22R43R2-ACCOUNT\] (baseline|reaped) ([^\r\n]+)", serial):
            values = {k: int(v, 16) for k, v in re.findall(r"(\w+)=([0-9A-F]+)", fields)}
            if label == "baseline":
                baseline = values
            elif values["processes"] == 0:
                assert values == baseline, (profile, values, baseline)
            accounts.append({"phase": label, **values})
        for name, shot in summary["screenshots"].items():
            assert sha(folder / (name + ".ppm")) == shot["sha256"]
        with Image.open(folder / "viewer-first.ppm") as first, Image.open(folder / "viewer-moved.ppm") as moved:
            x, y = (first.width-240)//2, (first.height-120)//2
            assert moved.getpixel((x+160+4, y+65+3)) == (43, 80, 111)
            assert ImageChops.difference(first.crop((x, y+24, x+240, y+120)),
                                        moved.crop((x, y+24, x+240, y+120))).getbbox()
        report["profiles"][profile] = {"reservation": summary["reservationInspection"]["id"],
            "gates": summary["gates"], "accounting": accounts, "screenshotsVerified": len(summary["screenshots"])}
    print(json.dumps(report, indent=2))


if __name__ == "__main__":
    main()

