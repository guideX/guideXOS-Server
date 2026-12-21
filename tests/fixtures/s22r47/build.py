"""Build the fixed-page protected Calculator and verify its pinned identity."""
import hashlib
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile

source = Path(__file__).resolve().parent
out = Path(sys.argv[1]).resolve()
out.mkdir(parents=True, exist_ok=True)
font = dict(zip(
    "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789+-: ",
    ("0e11111f111111 1e11111e11111e 0f10101010100f 1e11111111111e "
     "1f10101e10101f 1f10101e101010 0f10101311110f 1111111f111111 "
     "1f04040404041f 0702020212120c 11121418141211 1010101010101f "
     "111b1515111111 11191513111111 0e11111111110e 1e11111e101010 "
     "0e11111115120d 1e11111e141211 0f10100e01011e 1f040404040404 "
     "1111111111110e 11111111110a04 11111115151b11 11110a040a1111 "
     "11110a04040404 1f01020408101f 0e11131519110e 040c040404040e "
     "0e11010204081f 1e01010e01011e 02060a121f0202 1f10101e01011e "
     "0e10101e11110e 1f010204080808 0e11110e11110e 0e11110f01010e "
     "0004041f040400 0000001f000000 000c0c000c0c00 00000000000000").split()
))
bitmap = bytearray(240 * 96 // 8)

def pixel(x, y):
    if 0 <= x < 240 and 0 <= y < 96:
        p = y * 240 + x
        bitmap[p // 8] |= 1 << (7 - p % 8)

def text(label, x, y, scale=1):
    for ch in label:
        for row, bits in enumerate(bytes.fromhex(font[ch])):
            for col in range(5):
                if bits & (1 << (4-col)):
                    for dy in range(scale):
                        for dx in range(scale):
                            pixel(x+col*scale+dx, y+row*scale+dy)
        x += 6*scale

text("CALCULATOR", 8, 6, 2)
text("INTEGER", 8, 22)
for i, label in enumerate(("7","8","9","DIV","4","5","6","MUL","1","2","3","SUB","0","CLR","EQ","ADD")):
    x, y = (i % 4)*60, 32+(i//4)*16
    for xx in range(x,x+60):
        pixel(xx,y)
        pixel(xx,y+15)
    for yy in range(y,y+16):
        pixel(x,yy)
        pixel(x+59,yy)
    text(label,x+12,y+4)
glyphs = bytes(int(row, 16) << 3 for digit in "0123456789"
               for row in (font[digit][i:i+2] for i in range(0, 14, 2)))

def llvm(name):
    return shutil.which(name) or str(Path(os.environ.get("ProgramFiles", "C:/Program Files"))
                                     / "LLVM/bin" / (name + ".exe"))

with tempfile.TemporaryDirectory(dir=out) as temp:
    temp = Path(temp)
    (temp / "bitmap.bin").write_bytes(bitmap)
    (temp / "glyphs.bin").write_bytes(glyphs)
    obj, linked = temp / "app.o", temp / "linked.elf"
    subprocess.run(["nasm", "-f", "elf64", "-I", str(temp)+os.sep,
                    str(source/"app.asm"), "-o", str(obj)], check=True)
    subprocess.run([llvm("ld.lld"), "-m", "elf_x86_64", "-T", str(source/"layout.ld"),
                    "--build-id=none", str(obj), "-o", str(linked)], check=True)
    symbols = subprocess.check_output([llvm("llvm-nm"), "-n", str(linked)], text=True)
    subprocess.run([llvm("llvm-objcopy"), "--strip-all", "--strip-sections",
                    str(linked), str(out/"APP.ELF")], check=True)
image = (out/"APP.ELF").read_bytes()
offsets = {parts[2]: int(parts[0], 16) - 0x7f8000000000
           for line in symbols.splitlines() if len(parts := line.split()) == 3
           and parts[2] in ("calculator_exit", "calculator_guard")}
actual = {"bytes": len(image), "sha256": hashlib.sha256(image).hexdigest(), **offsets}
print(json.dumps(actual, indent=2))
manifest = json.loads((source / "manifest.json").read_text())
if any(actual[k] != manifest[k] for k in actual):
    raise ValueError("Calculator ELF identity mismatch")
