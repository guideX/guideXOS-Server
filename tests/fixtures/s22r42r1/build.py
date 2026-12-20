"""Build the pinned graphical Manifest Viewer and its monochrome artwork."""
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
font = {
'A':'0e11111f111111','B':'1e11111e11111e','C':'0f10101010100f',
'D':'1e11111111111e','E':'1f10101e10101f','F':'1f10101e101010',
'G':'0f10101311110f','H':'1111111f111111','I':'1f04040404041f',
'J':'0702020212120c','K':'11121418141211','L':'1010101010101f',
'M':'111b1515111111','N':'11191513111111','O':'0e11111111110e',
'P':'1e11111e101010','Q':'0e11111115120d','R':'1e11111e141211',
'S':'0f10100e01011e','T':'1f040404040404','U':'1111111111110e',
'V':'11111111110a04','W':'11111115151b11','X':'11110a040a1111',
'Y':'11110a04040404','Z':'1f01020408101f',
'0':'0e11131519110e','1':'040c040404040e','2':'0e11010204081f',
'5':'1f10101e01011e','6':'0e10101e11110e','9':'0e11110f01010e',
'.':'00000000000c0c',':':'000c0c000c0c00','/':'01010204081010',
'-':'0000001f000000',' ':'00000000000000'
}
bitmap = bytearray(240*96//8)
for line, y0 in [
    ('MANIFEST VIEWER', 4), ('PACMAN / APP.JSON', 23),
    ('READ ONLY / 956 B', 42), ('CLICK: SELECT', 61), ('Q: CLOSE  F: FAULT', 80)]:
    for index, ch in enumerate(line):
        rows = bytes.fromhex(font[ch])
        for row, bits in enumerate(rows):
            for col in range(5):
                if bits & (1 << (4-col)):
                    for dy in range(2):
                        for dx in range(2):
                            x, y = 8+index*12+col*2+dx, y0+row*2+dy
                            pos = y*240+x
                            bitmap[pos//8] |= 1 << (7-pos%8)

def llvm(name):
    return shutil.which(name) or str(Path(os.environ.get('ProgramFiles','C:/Program Files'))/'LLVM/bin'/(name+'.exe'))

with tempfile.TemporaryDirectory(dir=out) as temp:
    temp = Path(temp)
    (temp/'bitmap.bin').write_bytes(bitmap)
    obj, linked = temp/'app.o', temp/'linked.elf'
    subprocess.run(['nasm','-f','elf64','-I',str(temp)+os.sep,str(source/'app.asm'),'-o',str(obj)],check=True)
    subprocess.run([llvm('ld.lld'),'-m','elf_x86_64','-T',str(source/'layout.ld'),
                    '--build-id=none',str(obj),'-o',str(linked)],check=True)
    symbols = subprocess.check_output([llvm('llvm-nm'),'-n',str(linked)],text=True)
    subprocess.run([llvm('llvm-objcopy'),'--strip-all','--strip-sections',str(linked),
                    str(out/'APP.ELF')],check=True)
image = (out/'APP.ELF').read_bytes()
print('bytes',len(image),'sha256',hashlib.sha256(image).hexdigest())
for line in symbols.splitlines():
    if 'pilot_exit' in line or 'pilot_guard' in line:
        print(line)
manifest = json.loads((source/'manifest.json').read_text())
if len(image) != manifest['bytes'] or hashlib.sha256(image).hexdigest() != manifest['sha256']:
    raise ValueError('Graphical pilot identity mismatch')
