"""Build the fixed S22R37 ELF with NASM and LLVM's ELF linker."""
import hashlib
import os
import pathlib
import shutil
import subprocess
import sys
import tempfile

root = pathlib.Path(__file__).resolve().parents[3]
out = pathlib.Path(sys.argv[1]).resolve()
out.mkdir(parents=True, exist_ok=True)
fixture = root / 'tests/fixtures/s22r39'

def llvm_tool(name):
    found = shutil.which(name) or shutil.which(name + '.exe')
    if found:
        return found
    path = pathlib.Path(os.environ.get('ProgramFiles', 'C:/Program Files')) / 'LLVM/bin' / (name + '.exe')
    if not path.is_file():
        raise FileNotFoundError(name)
    return str(path)

with tempfile.TemporaryDirectory(dir=out) as temp:
    work = pathlib.Path(temp)
    manifest = work / 'tests/fixtures/s22r36-pacman-resource-app.json'
    manifest.parent.mkdir(parents=True)
    data = (root / 'tests/fixtures/s22r36-pacman-resource-app.json').read_bytes()
    data = data.replace(b'\r\n', b'\n').replace(b'\n', b'\r\n')
    if hashlib.sha256(data).hexdigest() != '3f3592e6c76053e323f16d48073e98c67d7f5702b8e47f0b507d6bfb3d126449':
        raise ValueError('unexpected resource fixture')
    manifest.write_bytes(data)
    obj, linked = work / 'app.o', work / 'linked.elf'
    subprocess.run(['nasm', '-f', 'elf64', str(fixture / 'app.asm'), '-o', str(obj)],
                   cwd=work, check=True)
    subprocess.run([llvm_tool('ld.lld'), '-m', 'elf_x86_64', '-T', str(fixture / 'layout.ld'),
                    '--build-id=none', '-s', str(obj), '-o', str(linked)], check=True)
    subprocess.run([llvm_tool('llvm-objcopy'), '--strip-sections', str(linked),
                    str(out / 'APP.ELF')], check=True)
digest = hashlib.sha256((out / 'APP.ELF').read_bytes()).hexdigest()
if digest != '2652755e4850d781fe18d09a18cfb0230b10ad8b4564bfd18db635438f102d6e':
    raise ValueError('ELF identity changed: ' + digest)
print('APP.ELF SHA256=' + digest)
