"""Collect the completed NAVHTTPS33 qualification evidence with SHA-256 hashes."""
import json
from pathlib import Path
import sys
import zipfile

from build_output_guard import REPO, check_output
from navhttps30_package import sha, pe_info, elf_info
from navhttps33_verify_capture import verify as verify_capture
from navhttps33_run import qualification_passed
from navhttps30_verify_transcript import verify as verify_transcript

ROOT = REPO / 'out/navhttps33-qualification'
DEST = REPO / 'docs/evidence/navhttps33'
RUNS = ('run-2ea2b0c023294f1c84fe0d340693e014', 'run-b51857d7e2ed4b8f8817c5edd83f54b2')
BUILDS = ('build-n33-aed6f22c', 'build-n33-ea98dbaa', 'build-n33-ea98dbaa-retry-f53fdae9')


def main():
    check_output(DEST, REPO / 'docs/evidence', tree=True).mkdir(exist_ok=True)
    entries = {}
    checks = {}
    for name in RUNS:
        folder = ROOT / name
        serial = (folder / 'serial.log').read_text(encoding='ascii', errors='replace')
        reboot = name == RUNS[1]
        if not qualification_passed(serial, reboot):
            raise ValueError(f'Incomplete guest assertions: {name}')
        first_boot = serial.split('[NAVHTTPS32] case=boot-no-retained-lease result=PASS', 2)[1] if reboot else serial
        verify_transcript(first_boot, (folder / 'fixture.jsonl').read_text(encoding='utf-8'))
        fixtures = [folder / 'fixture.jsonl']
        if reboot:
            fixtures.append(folder / 'reboot-fixture.jsonl')
        checks[name] = verify_capture(folder / 'network.pcap', fixtures)
        for p in sorted(folder.iterdir()):
            if p.is_file():
                entries[f'{name}/{p.name}'] = p
    for name in BUILDS:
        folder = ROOT / name
        record = json.loads((folder / 'build.json').read_text(encoding='utf-8'))
        build_name = next(arg.split('/')[-1] for arg in record['command'] if arg.startswith('BUILD_DIR='))
        binary = REPO / 'out' / build_name / 'bin'
        pe = pe_info(binary / 'kernel.pe')
        if any(rva or size for rva, size in pe['imports']):
            raise ValueError('Unexpected PE imports')
        for filename, digest in record['hashes'].items():
            if sha(binary / filename) != digest:
                raise ValueError(f'Build hash mismatch: {filename}')
        checks[name] = dict(pe=pe, elf=elf_info(binary / 'kernel.elf'), hashes=record['hashes'])
        for filename in ('build.json', 'build.log'):
            entries[f'{name}/{filename}'] = folder / filename
    for p in sorted((ROOT / 'hosted-final').iterdir()):
        if p.is_file():
            entries[f'hosted/{p.name}'] = p
    entries['historical/host-clock-events.json'] = REPO / 'out/navhttps32-guest-qualification/host-clock-events.json'
    entries['host-clock-events.json'] = ROOT / 'host-clock-events.json'
    for name in ('kernel/core/gxos_roughtime_navhttps30_guest.cpp', 'kernel/core/navhttps32_tls_checks.inc',
                 'tests/roughtime_navhttps30_fixture.py', 'tools/navhttps33_run.py'):
        checks.setdefault('qualification_sources', {})[name] = sha(REPO / name)
    archive = DEST / 'raw-evidence.zip'
    manifest = dict(checks=checks, files=[])
    with zipfile.ZipFile(archive, 'w', compression=zipfile.ZIP_DEFLATED, compresslevel=6) as z:
        for name, path in sorted(entries.items()):
            z.write(path, name)
            manifest['files'].append(dict(entry=name, size=path.stat().st_size, sha256=sha(path)))
    manifest['archive_sha256'] = sha(archive)
    (DEST / 'manifest.json').write_text(json.dumps(manifest, indent=2) + '\n', encoding='utf-8')
    print(json.dumps(dict(archive_sha256=manifest['archive_sha256'], checks=checks), indent=2))


if __name__ == '__main__':
    main()
