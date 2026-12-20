"""Build a private AMD64 UEFI loader with MinGW for RECOVERY9R1."""
import argparse
import hashlib
import json
from pathlib import Path
import shutil
import subprocess

root = Path(__file__).resolve().parents[2]
here = Path(__file__).resolve().parent
parser = argparse.ArgumentParser()
parser.add_argument("--output", type=Path, required=True)
out = parser.parse_args().output.resolve()
out.mkdir(parents=True, exist_ok=False)
src = root / "guideXOSBootLoader"
flags = ["-O2", "-ffreestanding", "-fno-exceptions", "-fno-rtti", "-fno-stack-protector",
         "-fno-builtin", "-mno-red-zone", "-maccumulate-outgoing-args", "-fshort-wchar",
         "-I", str(src), "-include", str(here / "boot-shim.h")]
commands, objects, inputs = [], [], []
def run(command):
    commands.append(command)
    subprocess.run(command, check=True)
def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()
for name in ("elf", "main", "fb_console", "guidexOSBootInfo_validation", "pci",
             "trampoline_msvc", "uefi_guids", "paging", "intrinsics"):
    source = src / (name + ".cpp")
    inputs.append(source)
    if name == "uefi_guids":
        # The headers declare these globals with C++ linkage.
        contents = source.read_text().replace('extern "C" {', "").replace("\n}\n", "\n", 1)
        source = out / "uefi_guids.cpp"
        source.write_text(contents)
    obj = out / (name + ".o")
    run(["g++", *flags, "-c", str(source), "-o", str(obj)])
    objects.append(str(obj))
extra = out / "intrinsics-extra.o"
run(["g++", *flags, "-c", str(here / "boot-intrinsics.cpp"), "-o", str(extra)])
objects.append(str(extra))
image = out / "BOOTX64.EFI"
run(["g++", "-nostdlib", "-Wl,--subsystem,10", "-Wl,--entry,_Z8efi_mainPvP17_EFI_SYSTEM_TABLE",
     "-Wl,--image-base,0", "-Wl,--no-insert-timestamp", "-o", str(image), *objects])
headers = list(src.rglob("*.h")) + [root / "kernel/core/include/kernel/ramdisk_integrity_diagnostic.h",
                                     here / "boot-shim.h", here / "boot-intrinsics.cpp"]
compiler = Path(shutil.which("g++")).resolve()
manifest = {"compiler": str(compiler), "compiler_sha256": digest(compiler),
            "version": subprocess.check_output(["g++", "--version"], text=True).splitlines()[0],
            "inputs": {str(p.relative_to(root)): digest(p) for p in inputs + headers},
            "commands": commands, "image_sha256": digest(image)}
(out / "build.json").write_text(json.dumps(manifest, indent=2) + "\n")
