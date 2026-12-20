"""Verify the delivered ISO, embedded FAT files and default build receipts."""
import argparse
import hashlib
import json
from pathlib import Path
from pyfatfs.PyFatFS import PyFatFS


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("delivery", type=Path)
    args = parser.parse_args()
    d = args.delivery
    def sha(path):
        with path.open("rb") as f:
            return hashlib.file_digest(f, "sha256").hexdigest()
    def receipt(name):
        return dict(line.split("=", 1) for line in (d / name).read_text().splitlines()
                    if "=" in line)
    default = receipt("default-build-identity.txt")
    diagnostic = receipt("diagnostic-build-identity.txt")
    assert default["buildStatus"] == diagnostic["buildStatus"] == "success"
    assert default["sourceWorktreeCleanAtBuildStart"] == diagnostic["sourceWorktreeCleanAtBuildStart"] == "true"
    assert default["sourceCommit"] == diagnostic["sourceCommit"] == "b79516b2d274e10a7905a811485daf158d666c87"
    assert default["kernelProfileFlags"] == "-DGXOS_PUBLIC_PREVIEW_SECURITY_PROFILE"
    for kind, r in (("default", default), ("diagnostic", diagnostic)):
        for filename, key in ((kind+"-kernel.elf", "artifact.kernel.sha256"),
                              (kind+"-BOOTX64.EFI", "artifact.bootloader.sha256")):
            assert sha(d / filename) == r[key], filename
    iso = d / "S22R43-TALLY-NOT-PUBLIC.iso"
    assert sha(iso) == "4f1a74b6c573e2b2172ce6dde633e2fb11ccdd2bfe446d3d9bfea85969b2cab1"
    report = json.loads((d / "diagnostic-iso-report.json").read_text())
    with iso.open("rb") as f:
        f.seek(report["bootImageLba"] * 2048)
        h = hashlib.sha256()
        remaining = report["bootImageBytes"]
        while remaining:
            chunk = f.read(min(remaining, 1024*1024))
            assert chunk
            h.update(chunk)
            remaining -= len(chunk)
    image = d / "diagnostic-UEFI.img"
    assert h.hexdigest() == report["bootImageSha256"] == sha(image)
    fat = PyFatFS(str(image), read_only=True)
    try:
        files = json.loads((d / "diagnostic-fat-report.json").read_text())["files"]
        for entry in files:
            data = fat.readbytes("/"+entry["path"])
            assert len(data) == entry["size"] and hashlib.sha256(data).hexdigest() == entry["sha256"], entry["path"]
    finally:
        fat.close()
    manifest = json.loads((d / "counter-manifest.json").read_text())
    assert sha(d / "APP.ELF") == manifest["sha256"]
    print(json.dumps({"status": "PASS", "source": default["sourceCommit"],
                      "isoSha256": sha(iso), "embeddedImageSha256": h.hexdigest(),
                      "fatFilesVerified": len(files), "defaultFlags": default["kernelProfileFlags"],
                      "defaultKernelSha256": default["artifact.kernel.sha256"],
                      "defaultLoaderSha256": default["artifact.bootloader.sha256"],
                      "counterSha256": manifest["sha256"]}, indent=2))


if __name__ == "__main__":
    main()
