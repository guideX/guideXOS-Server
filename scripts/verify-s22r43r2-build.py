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
    assert default["sourceCommit"] == diagnostic["sourceCommit"] == "f7e41586bf47eb9dfd61ca70cb2f72fbdde87d9c"
    assert default["kernelProfileFlags"] == "-DGXOS_PUBLIC_PREVIEW_SECURITY_PROFILE"
    for kind, r in (("default", default), ("diagnostic", diagnostic)):
        for filename, key in ((kind+"-kernel.elf", "artifact.kernel.sha256"),
                              (kind+"-BOOTX64.EFI", "artifact.bootloader.sha256")):
            assert sha(d / filename) == r[key], filename
    iso = d / "S22R43R2-SECURITY-NOT-PUBLIC.iso"
    assert sha(iso) == "f5df55a5a44b5e6b5da30ce62fd34c3833d26d6a232f768efdca90903972af2a"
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
    manifest = json.loads((d / "security-manifest.json").read_text())
    assert sha(d / "APP.ELF") == manifest["sha256"]
    import tempfile
    with tempfile.TemporaryDirectory() as temp:
        ramdisk = Path(temp)/"ramdisk.img"
        fat = PyFatFS(str(image), read_only=True)
        try:
            ramdisk.write_bytes(fat.readbytes("/ramdisk.img"))
        finally:
            fat.close()
        runtime = PyFatFS(str(ramdisk), read_only=True)
        try:
            payload = runtime.readbytes("/Diagnostics/APP.ELF")
            assert hashlib.sha256(payload).hexdigest() == manifest["sha256"]
        finally:
            runtime.close()
    print(json.dumps({"status": "PASS", "source": default["sourceCommit"],
                      "isoSha256": sha(iso), "embeddedImageSha256": h.hexdigest(),
                      "fatFilesVerified": len(files), "defaultFlags": default["kernelProfileFlags"],
                      "defaultKernelSha256": default["artifact.kernel.sha256"],
                      "defaultLoaderSha256": default["artifact.bootloader.sha256"],
                      "counterSha256": manifest["sha256"]}, indent=2))


if __name__ == "__main__":
    main()
