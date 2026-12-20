"""Build and verify an isolated public-operator diagnostic guest package."""
import argparse
import json
import os
from pathlib import Path
import re
import shutil
import subprocess

from build_output_guard import REPO, check_output
from navhttps30_build import FLAGS
from navhttps30_package import PACKAGE, MANIFEST, sha, pe_info, elf_info

ROOT = REPO / 'out/navhttps30-live-guest-qualification-r2'
ESP = ROOT / 'ESP'
RECORD = ROOT / 'manifest.json'
BASE_MANIFEST_SHA = '4e620431181f34d4b0c0db8a91f1922e611ee5844ac3d34afd1166398bf7f8e9'
LIVE_FLAGS = FLAGS + ' -DGXOS_NAVHTTPS30_PUBLIC_DIAGNOSTIC_ACTIVE'


def dependencies(obj):
    paths = set()
    for dep in obj.rglob('*.d'):
        rule = re.sub(r'\\\r?\n', ' ', dep.read_text(encoding='utf-8')).splitlines()[0]
        rhs = re.split(r':\s+', rule, maxsplit=1)
        if len(rhs) != 2:
            raise ValueError(f'Invalid dependency: {dep}')
        for name in re.findall(r'(?:\\ |[^\s])+', rhs[1]):
            path = (REPO / 'kernel' / name.replace('\\ ', ' ')).resolve()
            if REPO not in path.parents or not path.is_file():
                raise ValueError(f'Invalid dependency: {path}')
            paths.add(path)
    if not paths:
        raise ValueError('No kernel dependencies')
    paths.update(REPO / p for p in ('kernel/Makefile', 'kernel/arch/amd64/Makefile.arch',
                 'tools/navhttps30_live_package.py', 'tools/navhttps30_build.py', 'tools/build_output_guard.py'))
    return {p.relative_to(REPO).as_posix(): sha(p) for p in sorted(paths)}


def base_files():
    if sha(MANIFEST) != BASE_MANIFEST_SHA:
        raise ValueError('Base manifest identity changed')
    manifest = json.loads(MANIFEST.read_text(encoding='utf-8'))
    files = {}
    for row in manifest['files']:
        if row['path'].startswith('ESP/'):
            path = PACKAGE / row['path']
            if sha(path) != row['sha256']:
                raise ValueError('Base ESP identity changed: ' + row['path'])
            files[row['path'][4:]] = row['sha256']
    return files


def build():
    check_output(ROOT, ROOT.parent, tree=True)
    if ROOT.exists():
        raise ValueError('Output exists; preserve it and verify before rebuilding')
    base_files()
    ROOT.mkdir(parents=True)
    build_dir = check_output(ROOT / 'build', ROOT)
    build_dir.mkdir()
    temp = check_output(ROOT / 'tmp', ROOT)
    temp.mkdir()
    env = os.environ.copy()
    for key in list(env):
        if (key.upper().startswith(('GXOS_', 'GNUMAKE', 'MAKE', 'MFLAGS', 'GCC_', 'CL_')) or
                key.upper() in ('CFLAGS', 'CXXFLAGS', 'CPPFLAGS', 'LDFLAGS', 'CL', '_CL_', 'LINK', '_LINK_')):
            env.pop(key)
    env.update(TEMP=str(temp), TMP=str(temp), PYTHONDONTWRITEBYTECODE='1')
    make = shutil.which('mingw32-make') or shutil.which('gmake')
    if not make:
        raise ValueError('GNU make unavailable')
    commands, profiles, inputs = {}, {}, {}
    for profile, flags in (('ordinary', ''), ('qualification', LIVE_FLAGS)):
        relative = f'../out/navhttps30-live-guest-qualification-r2/build/{profile}'
        command = [make, 'SHELL=cmd.exe', 'ARCH=amd64', f'BUILD_DIR={relative}', f'OBJ_DIR={relative}/obj',
                   f'BIN_DIR={relative}/bin', f'KERNEL_PE={relative}/bin/kernel.pe',
                   f'KERNEL={relative}/bin/kernel.elf', 'EXTRA_CFLAGS=' + flags, '-j4']
        with (ROOT / f'{profile}-build.log').open('wb') as log:
            result = subprocess.run(command, cwd=REPO / 'kernel', env=env, stdout=log, stderr=subprocess.STDOUT)
        if result.returncode:
            raise ValueError(f'{profile} build failed ({result.returncode})')
        root = build_dir / profile
        elf, pe = root / 'bin/kernel.elf', root / 'bin/kernel.pe'
        elf_info(elf)
        info = pe_info(pe)
        if any(a or b for a, b in info['imports']):
            raise ValueError('Unexpected PE imports')
        commands[profile] = command
        profiles[profile] = dict(pe_sha256=sha(pe), elf_sha256=sha(elf), pe=info, exit_code=result.returncode)
        inputs.update(dependencies(root / 'obj'))
    elf = build_dir / 'qualification/bin/kernel.elf'
    shutil.copytree(PACKAGE / 'ESP', ESP)
    shutil.copyfile(elf, ESP / 'kernel.elf')
    files = {p.relative_to(ESP).as_posix(): sha(p) for p in ESP.rglob('*') if p.is_file()}
    data = dict(schema='guidexos.navhttps30.live-guest.v1', base_manifest_sha256=BASE_MANIFEST_SHA,
                source_head=subprocess.check_output(['git', 'rev-parse', 'HEAD'], cwd=REPO, text=True).strip(),
                commands=commands, profiles=profiles, flags=LIVE_FLAGS.split(), files=files,
                dependencies=inputs, elf_sha256=sha(elf), production_authorized=False)
    RECORD.write_text(json.dumps(data, indent=2) + '\n', encoding='utf-8')
    verify()


def verify():
    check_output(ROOT, ROOT.parent, tree=True)
    base = base_files()
    record = json.loads(RECORD.read_text(encoding='utf-8'))
    files = {p.relative_to(ESP).as_posix(): sha(p) for p in ESP.rglob('*') if p.is_file()}
    base['kernel.elf'] = record['elf_sha256']
    inputs = {}
    for profile in ('ordinary', 'qualification'):
        root = ROOT / 'build' / profile
        inputs.update(dependencies(root / 'obj'))
        row = record['profiles'][profile]
        if (sha(root / 'bin/kernel.elf') != row['elf_sha256'] or sha(root / 'bin/kernel.pe') != row['pe_sha256'] or
                any(a or b for a, b in pe_info(root / 'bin/kernel.pe')['imports'])):
            raise ValueError('Live build profile identity mismatch')
    if (record['schema'] != 'guidexos.navhttps30.live-guest.v1' or record['production_authorized'] is not False or
            record['files'] != files or files != base or record['flags'] != LIVE_FLAGS.split() or
            record['dependencies'] != inputs or record['elf_sha256'] != record['profiles']['qualification']['elf_sha256']):
        raise ValueError('Live package verification failed')


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('action', choices=('build', 'verify'))
    args = parser.parse_args()
    build() if args.action == 'build' else verify()
    print('NAVHTTPS30_LIVE_PACKAGE=PASS')
