"""Build the pinned freestanding Notepad ELF with LLVM and NASM."""
import hashlib, json, os, shutil, subprocess, sys, tempfile
from pathlib import Path
source=Path(__file__).resolve().parent
root=source.parents[2]
out=Path(sys.argv[1]).resolve()
out.mkdir(parents=True,exist_ok=True)
def llvm(name):
    found=shutil.which(name)
    return found or str(Path(os.environ.get("ProgramFiles","C:/Program Files"))/"LLVM/bin"/(name+".exe"))
with tempfile.TemporaryDirectory(dir=out) as td:
    t=Path(td)
    subprocess.run(["nasm","-f","elf64",str(source/"start.asm"),"-o",str(t/"start.o")],check=True)
    subprocess.run([llvm("clang++"),"--target=x86_64-unknown-none-elf","-Oz","-std=c++17",
        "-ffreestanding","-fno-exceptions","-fno-rtti","-fno-stack-protector",
        "-fno-unwind-tables","-fno-asynchronous-unwind-tables","-fpie","-fvisibility=hidden","-mno-red-zone",
        "-mgeneral-regs-only","-fno-builtin","-I",str(root/"kernel/core/include"),
        "-c",str(source/"app.cpp"),"-o",str(t/"app.o")],check=True)
    subprocess.run([llvm("ld.lld"),"-m","elf_x86_64","-T",str(source/"layout.ld"),
        "--build-id=none",str(t/"start.o"),str(t/"app.o"),"-o",str(t/"linked.elf")],check=True)
    symbols=subprocess.check_output([llvm("llvm-nm"),"-n",str(t/"linked.elf")],text=True)
    subprocess.run([llvm("llvm-objcopy"),"--strip-all","--strip-sections",
        str(t/"linked.elf"),str(out/"APP.ELF")],check=True)
image=(out/"APP.ELF").read_bytes()
offsets={p[2]:int(p[0],16)-0x7f8000000000 for line in symbols.splitlines()
         if len(p:=line.split())==3 and p[2] in ("notepad_exit","notepad_guard")}
actual={"bytes":len(image),"sha256":hashlib.sha256(image).hexdigest(),**offsets}
print(json.dumps(actual,indent=2))
if "--identify" not in sys.argv:
    manifest=json.loads((source/"manifest.json").read_text())
    if any(manifest[k]!=v for k,v in actual.items()): raise ValueError("Notepad identity mismatch")
