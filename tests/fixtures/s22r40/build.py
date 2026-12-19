"""Build and verify the pinned S22R40 Manifest Viewer image."""
import hashlib
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile

root = Path(__file__).resolve().parents[3]
source = Path(__file__).resolve().parent
out = Path(sys.argv[1]).resolve()
out.mkdir(parents=True, exist_ok=True)
manifest = json.loads((source / 'manifest.json').read_text(encoding='utf-8'))

def llvm(name):
    found = shutil.which(name)
    if found:
        return found
    path = Path(os.environ.get('ProgramFiles', 'C:/Program Files')) / 'LLVM/bin' / (name + '.exe')
    if not path.is_file():
        raise FileNotFoundError(name)
    return str(path)

with tempfile.TemporaryDirectory(dir=out) as temp:
    temp = Path(temp)
    obj, linked = temp / 'app.o', temp / 'linked.elf'
    subprocess.run(['nasm', '-f', 'elf64', str(source / 'app.asm'), '-o', str(obj)], check=True)
    subprocess.run([llvm('ld.lld'), '-m', 'elf_x86_64', '-T', str(source / 'layout.ld'),
                    '--build-id=none', str(obj), '-o', str(linked)], check=True)
    subprocess.run([llvm('llvm-objcopy'), '--strip-all', '--strip-sections', str(linked),
                    str(out / 'APP.ELF')], check=True)
image = (out / 'APP.ELF').read_bytes()
digest = hashlib.sha256(image).hexdigest()
if len(image) != manifest['bytes'] or digest != manifest['sha256']:
    raise ValueError(f'Unexpected image: {len(image)} bytes, {digest}')
print('Manifest Viewer SHA256=' + digest)
