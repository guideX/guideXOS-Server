"""Stage and verify the isolated NAVHTTPS30 UEFI guest package."""
import argparse
import hashlib
import json
import os
from pathlib import Path, PurePosixPath
import shutil
import struct
import subprocess

from navhttps30_paths import REPO, ROOT, checked
from navhttps30_build import build_environment, run
from navhttps30_sources import RECORD as SOURCE_RECORD, verify as verify_sources

POLICY = 'assets/time/roughtime-source-policy-candidate-navhttps29-v1.json'
INPUTS = (POLICY, 'tests/roughtime_navhttps30_fixture.py',
          'kernel/core/roughtime_multisource_guest_fixture_keys.h',
          'scripts/fixtures/navigator-validated-root-ca-bundle.pem')
PACKAGE = ROOT / 'package'
MANIFEST = PACKAGE / 'manifest.json'


def sha(path):
    h = hashlib.sha256()
    with path.open('rb') as f:
        for block in iter(lambda: f.read(1024 * 1024), b''):
            h.update(block)
    return h.hexdigest()


def pe_info(path):
    with path.open('rb') as f:
        head = f.read(4096)
    if len(head) < 64 or head[:2] != b'MZ':
        raise ValueError('missing DOS header')
    offset = struct.unpack_from('<I', head, 60)[0]
    if offset + 24 + 240 > len(head) or head[offset:offset + 4] != b'PE\0\0':
        raise ValueError('invalid PE header')
    machine = struct.unpack_from('<H', head, offset + 4)[0]
    opt = offset + 24
    magic = struct.unpack_from('<H', head, opt)[0]
    if magic != 0x20b or machine != 0x8664:
        raise ValueError('expected x64 PE32+')
    entry = struct.unpack_from('<I', head, opt + 16)[0]
    subsystem = struct.unpack_from('<H', head, opt + 68)[0]
    directories = struct.unpack_from('<I', head, opt + 108)[0]
    if directories < 14:
        raise ValueError('incomplete PE directories')
    imports = [struct.unpack_from('<II', head, opt + 112 + 8 * i) for i in (1, 11, 12, 13)]
    return dict(machine=machine, magic=magic, entry=entry, subsystem=subsystem, imports=imports)


def elf_info(path):
    with path.open('rb') as f:
        head = f.read(64)
    if len(head) != 64 or head[:6] != b'\x7fELF\x02\x01' or struct.unpack_from('<H', head, 18)[0] != 62:
        raise ValueError('expected little-endian AMD64 ELF64')
    return dict(machine=62, entry=struct.unpack_from('<Q', head, 24)[0])


def fat_file(image, target):
    """Read a bounded file from the generated FAT32 image, including long names."""
    with image.open('rb') as f:
        boot = f.read(512)
        if len(boot) != 512 or boot[510:512] != b'\x55\xaa':
            raise ValueError('invalid FAT boot sector')
        sector = struct.unpack_from('<H', boot, 11)[0]
        cluster_sectors = boot[13]
        reserved = struct.unpack_from('<H', boot, 14)[0]
        fats = boot[16]
        fat_sectors = struct.unpack_from('<I', boot, 36)[0]
        root = struct.unpack_from('<I', boot, 44)[0]
        if sector != 512 or not 1 <= cluster_sectors <= 128 or not reserved or not fats or not fat_sectors:
            raise ValueError('invalid FAT32 geometry')
        cluster_size = sector * cluster_sectors
        data_start = (reserved + fats * fat_sectors) * sector
        size = image.stat().st_size

        def clusters(start, limit):
            seen = set()
            while 2 <= start < 0x0ffffff8:
                if start in seen or len(seen) >= limit:
                    raise ValueError('FAT cluster chain exceeds bound')
                seen.add(start)
                pos = data_start + (start - 2) * cluster_size
                if pos + cluster_size > size or start * 4 + 4 > fat_sectors * sector:
                    raise ValueError('FAT cluster outside image')
                f.seek(pos)
                yield f.read(cluster_size)
                f.seek(reserved * sector + start * 4)
                start = struct.unpack('<I', f.read(4))[0] & 0x0fffffff

        current = root
        parts = PurePosixPath(target).parts
        for index, wanted in enumerate(parts):
            found = None
            long_parts = {}
            for block in clusters(current, 1024):
                for off in range(0, len(block), 32):
                    entry = block[off:off + 32]
                    if entry[0] == 0:
                        break
                    if entry[0] == 0xe5:
                        long_parts = {}
                        continue
                    if entry[11] == 0x0f:
                        long_parts[entry[0] & 0x1f] = entry[1:11] + entry[14:26] + entry[28:32]
                        continue
                    short = entry[:8].decode('ascii', 'replace').rstrip() + '.' + entry[8:11].decode('ascii', 'replace').rstrip()
                    short = short.rstrip('.')
                    name = (b''.join(long_parts[k] for k in sorted(long_parts)).decode('utf-16le', 'replace')
                            .split('\0', 1)[0].rstrip('\uffff')) if long_parts else short
                    long_parts = {}
                    if name.lower() == wanted.lower() or short.lower() == wanted.lower():
                        found = entry
                        break
                if found is not None:
                    break
            if found is None:
                raise ValueError(f'FAT file missing: {target}')
            current = (struct.unpack_from('<H', found, 20)[0] << 16) | struct.unpack_from('<H', found, 26)[0]
            if index < len(parts) - 1 and not found[11] & 0x10:
                raise ValueError(f'FAT path is not a directory: {wanted}')
        length = struct.unpack_from('<I', found, 28)[0]
        if found[11] & 0x10 or length > 2 * 1024 * 1024:
            raise ValueError('FAT file exceeds verification bound')
        data = b''.join(clusters(current, max(1, (length + cluster_size - 1) // cluster_size)))
        if len(data) < length:
            raise ValueError('truncated FAT file')
        return data[:length]


def stage():
    checked(ROOT, tree=True)
    esp = checked(PACKAGE / 'ESP')
    if esp.exists():
        raise SystemExit('Package already exists; preserve it and verify it before staging again')
    loader = checked(ROOT / 'build/loader/bin/guideXOSBootLoader.exe')
    kernel = checked(ROOT / 'build/qualification/bin/kernel.elf')
    if pe_info(loader)['subsystem'] != 10 or not pe_info(loader)['entry']:
        raise SystemExit('Loader is not an x64 UEFI application')
    elf_info(kernel)
    esp.mkdir(parents=True)
    (esp / 'EFI/BOOT').mkdir(parents=True)
    shutil.copyfile(loader, esp / 'EFI/BOOT/BOOTX64.EFI')
    shutil.copyfile(kernel, esp / 'kernel.elf')
    (esp / 'startup.nsh').write_text('FS0:\\EFI\\BOOT\\BOOTX64.EFI\n', encoding='ascii')
    for relative in INPUTS:
        dest = checked(PACKAGE / 'fixtures' / relative)
        dest.parent.mkdir(parents=True, exist_ok=True)
        shutil.copyfile(REPO / relative, dest)
    env = build_environment()
    env.update(GXOS_NAVIGATOR_HTTPS_POLICY='controlled-qualification',
               GXOS_NAVIGATOR_PRODUCTION_CA_BUNDLE_SOURCE=str(REPO / INPUTS[-1]))
    run(['powershell', '-NoProfile', '-ExecutionPolicy', 'Bypass', '-File',
         str(REPO / 'scripts/generate-wallpaper-pack.ps1'), '-InputDir', str(REPO / 'assets/Backgrounds'),
         '-OutputDir', str(checked(ROOT / 'efi-staging/wallpaper-pack', tree=True)),
         '-RoughtimePolicySource', str(REPO / POLICY),
         '-OutputImage', str(checked(esp / 'ramdisk.img'))], REPO, ROOT / 'evidence/esp-staging.log', env)
    files = []
    for p in sorted(PACKAGE.rglob('*')):
        if p.is_file() and p != MANIFEST:
            files.append(dict(path=p.relative_to(PACKAGE).as_posix(), size=p.stat().st_size, sha256=sha(p)))
    builds = []
    for relative in ('build/loader/bin/guideXOSBootLoader.exe', 'build/ordinary/bin/kernel.pe',
                     'build/ordinary/bin/kernel.elf', 'build/qualification/bin/kernel.pe',
                     'build/qualification/bin/kernel.elf'):
        p = checked(ROOT / relative)
        builds.append(dict(path=relative, size=p.stat().st_size, sha256=sha(p)))
    config = json.loads((ROOT / 'evidence/build-configuration.json').read_text(encoding='utf-8'))
    MANIFEST.write_text(json.dumps(dict(schema='guidexos.navhttps30.boot-package.v1',
        build=config, scenario='production_validated', qualification='NAVHTTPS29 chained fixture',
        source_inputs_sha256=sha(SOURCE_RECORD), production_time_authorized=False,
        public_https_enabled=False, files=files, builds=builds), indent=2) + '\n',
        encoding='utf-8')
    verify()


def verify():
    errors = []
    try:
        checked(ROOT, tree=True)
        if not (PACKAGE / 'ESP/EFI/BOOT/BOOTX64.EFI').is_file():
            return ['missing EFI boot image: ESP/EFI/BOOT/BOOTX64.EFI']
        if MANIFEST.stat().st_size > 65536:
            raise ValueError('manifest exceeds 64 KiB')
        manifest = json.loads(MANIFEST.read_text(encoding='utf-8'))
    except (OSError, ValueError) as exc:
        return [f'manifest: {exc}']
    if (manifest.get('schema') != 'guidexos.navhttps30.boot-package.v1' or
            manifest.get('production_time_authorized') is not False or
            manifest.get('public_https_enabled') is not False or
            manifest.get('scenario') != 'production_validated'):
        errors.append('manifest authorization or scenario mismatch')
    try:
        if sha(SOURCE_RECORD) != manifest.get('source_inputs_sha256'):
            errors.append('source input record hash mismatch')
        verify_sources()
    except (OSError, ValueError, KeyError) as exc:
        errors.append(f'source inputs: {exc}')
    flags = manifest.get('build', {}).get('qualification_flags', [])
    if '-DGXOS_NAVHTTPS29_GUEST_QUALIFICATION_ACTIVE' not in flags or '-DGXOS_NAVHTTPS30_GUEST_QUALIFICATION_ACTIVE' not in flags:
        errors.append('qualification feature flags missing')
    expected = {'ESP/EFI/BOOT/BOOTX64.EFI', 'ESP/kernel.elf', 'ESP/ramdisk.img', 'ESP/startup.nsh'}
    expected.update('fixtures/' + p for p in INPUTS)
    inventory = manifest.get('files', [])
    if len(inventory) > 100 or len({r.get('path') for r in inventory}) != len(inventory):
        errors.append('invalid file inventory count or duplicate paths')
    names = {r.get('path') for r in inventory}
    for missing in sorted(expected - names):
        errors.append(f'not inventoried: {missing}')
    for row in inventory:
        name = row.get('path', '')
        try:
            relative = PurePosixPath(name)
            if not name or '\\' in name or relative.is_absolute() or '..' in relative.parts:
                raise ValueError('invalid package-relative path')
            p = checked(PACKAGE / name)
            if PACKAGE not in p.parents:
                raise ValueError('path escapes package')
            if not p.is_file() or p.stat().st_size != row['size'] or sha(p) != row['sha256']:
                errors.append(f'missing or mismatched: {name}')
        except (ValueError, OSError, KeyError) as exc:
            errors.append(f'{name}: {exc}')
    for relative in INPUTS:
        try:
            if sha(PACKAGE / 'fixtures' / relative) != sha(REPO / relative):
                errors.append(f'fixture differs from repository: {relative}')
        except OSError as exc:
            errors.append(f'{relative}: {exc}')
    builds = manifest.get('builds', [])
    expected_builds = {'build/loader/bin/guideXOSBootLoader.exe', 'build/ordinary/bin/kernel.pe',
                       'build/ordinary/bin/kernel.elf', 'build/qualification/bin/kernel.pe',
                       'build/qualification/bin/kernel.elf'}
    if {r.get('path') for r in builds} != expected_builds:
        errors.append('build inventory mismatch')
    for row in builds:
        try:
            if row.get('path') not in expected_builds:
                raise ValueError('unexpected build path')
            p = checked(ROOT / row['path'])
            if not p.is_file() or p.stat().st_size != row['size'] or sha(p) != row['sha256']:
                errors.append(f'build artifact mismatch: {row["path"]}')
            if p.suffix == '.pe' and any(a or b for a, b in pe_info(p)['imports']):
                errors.append(f'unexpected PE imports: {row["path"]}')
            if p.suffix == '.elf':
                elf_info(p)
        except (ValueError, OSError, KeyError) as exc:
            errors.append(f'build {row.get("path")}: {exc}')
    for name, source, kind in [('EFI/BOOT/BOOTX64.EFI', 'build/loader/bin/guideXOSBootLoader.exe', 'efi'),
                               ('kernel.elf', 'build/qualification/bin/kernel.elf', 'elf')]:
        try:
            p = PACKAGE / 'ESP' / name
            if sha(p) != sha(ROOT / source):
                errors.append(f'staged image differs from build: {name}')
            if kind == 'efi' and (pe_info(p)['subsystem'] != 10 or not pe_info(p)['entry']):
                errors.append('EFI loader is not a bootable x64 UEFI application')
            if kind == 'elf':
                elf_info(p)
        except (ValueError, OSError) as exc:
            errors.append(f'{name}: {exc}')
    try:
        image = PACKAGE / 'ESP/ramdisk.img'
        policy = fat_file(image, 'config/navigator/https-policy.txt').strip()
        if policy != b'controlled-qualification':
            errors.append('ramdisk HTTPS policy is not controlled qualification')
        if fat_file(image, 'certs/ca-bundle.pem') != (REPO / INPUTS[-1]).read_bytes():
            errors.append('ramdisk controlled CA differs from fixture')
        if fat_file(image, 'config/navigator/roughtime-policy.json') != (REPO / POLICY).read_bytes():
            errors.append('ramdisk source policy differs from candidate')
        fat_file(image, 'certs/ca-bundle.manifest')
    except (ValueError, OSError, struct.error) as exc:
        errors.append(f'ramdisk: {exc}')
    try:
        policy = json.loads((REPO / POLICY).read_text(encoding='utf-8'))
        if (policy['approval_state'] != 'not-approved' or policy['production_trust_enabled'] is not False or
                policy['source_policy']['required_independent_operator_count'] != 3):
            errors.append('production source policy boundary changed')
    except (OSError, ValueError, KeyError) as exc:
        errors.append(f'source policy: {exc}')
    return errors


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('action', choices=('stage', 'verify'))
    args = parser.parse_args()
    if args.action == 'stage':
        stage()
    failures = verify()
    if failures:
        for failure in failures:
            print('INVALID', failure)
        raise SystemExit(1)
    print('NAVHTTPS30_PACKAGE=PASS')
