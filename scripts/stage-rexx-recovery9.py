"""Stage a private diagnostic ESP. Never overwrites an existing directory."""
import argparse
import hashlib
import json
from pathlib import Path
import shutil


def digest(path):
    h = hashlib.sha256()
    with path.open("rb") as stream:
        for block in iter(lambda: stream.read(1024 * 1024), b""):
            h.update(block)
    return h.hexdigest()


def main():
    parser = argparse.ArgumentParser()
    for name in ("kernel", "template-esp", "firmware", "output"):
        parser.add_argument("--" + name, type=Path, required=True)
    parser.add_argument("--bootloader", type=Path, help="Use a separately built private UEFI loader")
    args = parser.parse_args()
    kernel, template, firmware, out = (p.resolve() for p in
        (args.kernel, args.template_esp, args.firmware, args.output))
    if out.exists() or out == template or template in out.parents:
        parser.error("output must be a new directory outside the template")
    bootloader = args.bootloader.resolve() if args.bootloader else template / "EFI/BOOT/BOOTX64.EFI"
    for path in (kernel, firmware, bootloader,
                 template / "ramdisk.img"):
        if not path.is_file():
            parser.error(f"missing input {path}")
    out.mkdir(parents=True)
    esp = out / "esp"
    (esp / "EFI/BOOT").mkdir(parents=True)
    shutil.copy2(bootloader, esp / "EFI/BOOT/BOOTX64.EFI")
    shutil.copy2(kernel, esp / "kernel.elf")
    shutil.copy2(template / "ramdisk.img", esp / "ramdisk.img")
    for name in ("Apps", "desktop.cfg", "startup.nsh"):
        source = template / name
        if source.is_dir():
            shutil.copytree(source, esp / name)
        elif source.is_file():
            shutil.copy2(source, esp / name)
    shutil.copy2(firmware, out / "firmware.fd")
    files = {p.relative_to(out).as_posix(): digest(p)
             for p in sorted(out.rglob("*")) if p.is_file()}
    esp_files = {k: v for k, v in files.items() if k.startswith("esp/")}
    image_hash = hashlib.sha256(json.dumps(esp_files, sort_keys=True,
                              separators=(",", ":")).encode()).hexdigest()
    manifest = {"schema": "guidexos.rexx.recovery9.media.v1",
                "kind": "private-esp-directory", "esp_tree_sha256": image_hash,
                "files_sha256": files, "template": str(template),
                "kernel_input": str(kernel), "firmware_input": str(firmware)}
    manifest["bootloader_input"] = str(bootloader)
    (out / "media-manifest.json").write_text(json.dumps(manifest, indent=2) + "\n",
                                              encoding="utf-8")


if __name__ == "__main__":
    main()
