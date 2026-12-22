"""Build the pinned Paint diagnostic ELF."""
import hashlib, json, os, shutil, subprocess, sys, tempfile
from pathlib import Path
source=Path(__file__).resolve().parent
out=Path(sys.argv[1]).resolve()
out.mkdir(parents=True,exist_ok=True)
font={
 "P":"1e11111e101010","E":"1f10101e10101f","N":"11191513111111",
 "C":"0f10101010100f","L":"1010101010101f","A":"0e11111f111111",
 "R":"1e11111e141211","S":"0f10100e01011e"," ": "00000000000000"
}
toolbar=bytearray(480)
def pixel(x,y):
 if 0<=x<240 and 0<=y<16:
  n=y*240+x
  toolbar[n//8]|=1<<(n%8)
for i,label in enumerate(("PEN","ERASER","CLEAR")):
 for x in range(i*80,(i+1)*80): pixel(x,15)
 for y in range(16): pixel(i*80,y)
 for j,ch in enumerate(label):
  for y,b in enumerate(bytes.fromhex(font[ch])):
   for x in range(5):
    if b & (1<<(4-x)): pixel(i*80+8+j*6+x,4+y)
def llvm(name):
 return shutil.which(name) or str(Path(os.environ.get("ProgramFiles","C:/Program Files"))/"LLVM/bin"/(name+".exe"))
with tempfile.TemporaryDirectory(dir=out) as tmp:
 t=Path(tmp)
 (t/"toolbar.bin").write_bytes(toolbar)
 subprocess.run(["nasm","-f","elf64","-I",str(t)+os.sep,str(source/"app.asm"),"-o",str(t/"app.o")],check=True)
 subprocess.run([llvm("ld.lld"),"-m","elf_x86_64","-T",str(source/"layout.ld"),"--build-id=none",str(t/"app.o"),"-o",str(t/"linked.elf")],check=True)
 symbols=subprocess.check_output([llvm("llvm-nm"),"-n",str(t/"linked.elf")],text=True)
 subprocess.run([llvm("llvm-objcopy"),"--strip-all","--strip-sections",str(t/"linked.elf"),str(out/"APP.ELF")],check=True)
image=(out/"APP.ELF").read_bytes()
offsets={p[2]:int(p[0],16)-0x7f8000000000 for line in symbols.splitlines() if len(p:=line.split())==3 and p[2] in ("paint_exit","paint_guard")}
actual={"bytes":len(image),"sha256":hashlib.sha256(image).hexdigest(),**offsets}
print(json.dumps(actual,indent=2))
if "--identify" not in sys.argv:
 manifest=json.loads((source/"manifest.json").read_text())
 if any(manifest[k]!=v for k,v in actual.items()): raise ValueError("Paint identity mismatch")
