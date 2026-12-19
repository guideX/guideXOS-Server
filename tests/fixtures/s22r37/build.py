"""Build the fixed S22R37 ELF from NASM ELF64 object code."""
import hashlib
import pathlib
import subprocess
import sys
import tempfile

root = pathlib.Path(__file__).resolve().parents[3]
out = pathlib.Path(sys.argv[1]).resolve()
out.mkdir(parents=True, exist_ok=True)
fixture = root / 'tests/fixtures/s22r37'
with tempfile.TemporaryDirectory(dir=out) as temp:
    work = pathlib.Path(temp)
    manifest = work / 'tests/fixtures/s22r36-pacman-resource-app.json'
    manifest.parent.mkdir(parents=True)
    # Match the accepted boot manifest byte identity on every checkout.
    data = (root / 'tests/fixtures/s22r36-pacman-resource-app.json').read_bytes()
    data = data.replace(b'\r\n', b'\n').replace(b'\n', b'\r\n')
    if hashlib.sha256(data).hexdigest() != '3f3592e6c76053e323f16d48073e98c67d7f5702b8e47f0b507d6bfb3d126449':
        raise ValueError('unexpected resource fixture')
    manifest.write_bytes(data)
    obj = work / 'app.o'
    subprocess.run(['nasm', '-f', 'elf64', str(fixture / 'app.asm'), '-o', str(obj)],
                   cwd=work, check=True)
    subprocess.run([sys.executable, str(fixture / 'link.py'), str(obj),
                    str(fixture / 'layout.ld'), str(out / 'APP.ELF')], check=True)
digest = hashlib.sha256((out / 'APP.ELF').read_bytes()).hexdigest()
if digest != 'ce063354dcd4f89fc285dd956f2dfabdf49c03b9685af789920bc0ff8788e840':
    raise ValueError('ELF identity changed: ' + digest)
print('APP.ELF SHA256=' + digest)
