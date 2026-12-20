"""Qualify the unchanged NAVHTTPS30 package through QAC with separate evidence."""
import argparse
import hashlib
import json
from pathlib import Path
import shutil
import socket
import subprocess
import sys
import time
import uuid
from unittest.mock import patch

from build_output_guard import REPO, check_output
from navhttps30_guest import QEMU, OVMF, qac_path, qemu_owners, stop_owned_guest
import navhttps30_package as package
from navhttps30_package import PACKAGE, MANIFEST, sha, pe_info, elf_info
import navhttps30_sources as sources
from navhttps30_verify_transcript import verify as verify_transcript

ROOT = REPO / 'out/navhttps31-guest-qualification'
MANIFEST_SHA = '4e620431181f34d4b0c0db8a91f1922e611ee5844ac3d34afd1166398bf7f8e9'
KERNEL_SHA = '63bfbca3a4957f652d8e61efb77362f319e58935a489edcb08516ee7beaf6168'
EFI_SHA = '82802425dcf56e4c3a1322247e75023302b800549544c1d9bdbf9f94d8f70afd'
SNAPSHOT = 'ac70d7ec5508eda42356c1856a56a21a0ba327f1'
SOURCE_SHA = 'e78acd8aa7d94b3447ebe15f329272d5723048f409035791289ab60d0c2d73a1'


def verify_snapshot():
    """Check the original build inputs against current files or the verified snapshot."""
    if sha(sources.RECORD) != SOURCE_SHA:
        raise ValueError('Source input record hash mismatch')
    recorded = json.loads(sources.RECORD.read_text(encoding='utf-8'))['files']
    current = sources.inputs()
    if [r['path'] for r in recorded] != [r['path'] for r in current]:
        raise ValueError('Source input inventory changed')
    historical = []
    for old, now in zip(recorded, current):
        if old == now:
            continue
        path = old['path']
        # The original checkout contains both LF and CRLF files. Accept only
        # the exact recorded bytes from the blob or Git's checkout filter.
        versions = (subprocess.check_output(['git', 'cat-file', mode, f'{SNAPSHOT}:{path}'], cwd=REPO)
                    for mode in ('-p', '--filters'))
        if not any(len(data) == old['size'] and hashlib.sha256(data).hexdigest() == old['sha256']
                   for data in versions):
            raise ValueError(f'Original input cannot be verified: {path}')
        historical.append(path)
    return historical


def write_json(path, value):
    check_output(path, ROOT).write_text(json.dumps(value, indent=2) + '\n', encoding='utf-8')


def admission(qac, folder, label):
    results = {}
    for command in ('status', 'list'):
        p = subprocess.run([str(qac), command], capture_output=True, text=True, timeout=20)
        results[command] = dict(exit_code=p.returncode, stdout=p.stdout, stderr=p.stderr)
    owners = qemu_owners()
    results['qemu_processes'] = owners
    write_json(folder / f'qac-{label}.json', results)
    return (not owners and all(results[c]['exit_code'] == 0 for c in ('status', 'list'))
            and 'Coordinator: Online' in results['status']['stdout']
            and 'Recovery: Required' not in results['status']['stdout']
            and 'Reservations: 0' in results['list']['stdout'])


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--seconds', type=int, default=240)
    args = parser.parse_args()
    if not 30 <= args.seconds <= 280:
        parser.error('seconds must be 30–280')
    check_output(ROOT, ROOT.parent, tree=True)
    ROOT.mkdir(parents=True, exist_ok=True)
    folder = check_output(ROOT / uuid.uuid4().hex, ROOT)
    folder.mkdir()
    print('Evidence:', folder, flush=True)
    historical = verify_snapshot()
    with patch.object(package, 'verify_sources', lambda: None):
        failures = package.verify()
    if failures:
        write_json(folder / 'verification.json', dict(failures=failures))
        raise RuntimeError('Package verification failed')
    esp = check_output(folder / 'ESP', ROOT, tree=True)
    shutil.copytree(PACKAGE / 'ESP', esp)
    source = {p.relative_to(PACKAGE / 'ESP').as_posix(): sha(p)
              for p in (PACKAGE / 'ESP').rglob('*') if p.is_file()}
    copied = {p.relative_to(esp).as_posix(): sha(p) for p in esp.rglob('*') if p.is_file()}
    if source != copied or sha(MANIFEST) != MANIFEST_SHA or copied['kernel.elf'] != KERNEL_SHA or copied['EFI/BOOT/BOOTX64.EFI'] != EFI_SHA:
        raise RuntimeError('Candidate or staged copy hash mismatch')
    efi = pe_info(esp / 'EFI/BOOT/BOOTX64.EFI')
    elf_info(esp / 'kernel.elf')
    if efi['subsystem'] != 10 or not efi['entry']:
        raise RuntimeError('Not a bootable x64 UEFI application')
    write_json(folder / 'verification.json', dict(manifest_sha256=sha(MANIFEST), files=copied,
               source_snapshot=SNAPSHOT, historical_source_files=historical,
               source_inputs_sha256=sha(PACKAGE.parent / 'evidence/source-inputs.json'), efi=efi,
               qemu_sha256=sha(QEMU), firmware_sha256=sha(OVMF)))
    qac = qac_path()
    if not admission(qac, folder, 'preflight'):
        print('NAVHTTPS31_QAC=BLOCKED', flush=True)
        return 2
    serial = folder / 'serial.log'
    fixture_log = folder / 'fixture.jsonl'
    with socket.socket() as s:
        s.bind(('127.0.0.1', 0))
        port = s.getsockname()[1]
    name = 'NAVHTTPS31-' + folder.name
    fixture = guest = None
    started = False
    try:
        with fixture_log.open('wb') as out, (folder / 'fixture.stderr.log').open('wb') as err:
            fixture = subprocess.Popen([sys.executable, '-B', str(REPO / 'tests/roughtime_navhttps30_fixture.py'),
                '--seconds', str(args.seconds + 15)], cwd=REPO, stdout=out, stderr=err,
                creationflags=subprocess.CREATE_NO_WINDOW)
        deadline = time.monotonic() + 10
        while time.monotonic() < deadline:
            if fixture.poll() is not None:
                raise RuntimeError('Fixture exited before readiness')
            if '"event": "ready"' in fixture_log.read_text(encoding='utf-8'):
                break
            time.sleep(0.1)
        else:
            raise RuntimeError('Fixture readiness timed out')
        if not admission(qac, folder, 'before-run'):
            print('NAVHTTPS31_QAC=BLOCKED', flush=True)
            return 2
        command = [str(qac), 'run', '--project', 'guideXOSServer', '--mode', 'acceptance', '--', str(QEMU),
            '-machine', 'pc', '-m', '1024M', '-vga', 'std', '-display', 'none',
            '-drive', f'if=pflash,format=raw,readonly=on,file={OVMF.as_posix()}',
            '-drive', f'file=fat:rw:{esp.as_posix()},format=raw,if=ide,index=0',
            '-serial', f'file:{serial.as_posix()}', '-no-reboot', '-rtc', 'base=utc,clock=host',
            '-netdev', 'user,id=net0', '-device', 'e1000,netdev=net0',
            '-object', f'filter-dump,id=capture,netdev=net0,file={folder.as_posix()}/network.pcap',
            '-object', 'rng-builtin,id=rng0', '-device', 'virtio-rng-pci,rng=rng0,disable-modern=on,max-bytes=1024,period=1000',
            '-qmp', f'tcp:127.0.0.1:{port},server=on,wait=off', '-name', name]
        write_json(folder / 'command.json', command)
        with (folder / 'qac.stdout.log').open('wb') as out, (folder / 'qac.stderr.log').open('wb') as err:
            guest = subprocess.Popen(command, cwd=REPO, stdout=out, stderr=err,
                creationflags=subprocess.CREATE_NEW_PROCESS_GROUP | subprocess.CREATE_NO_WINDOW)
            started = True
            deadline = time.monotonic() + args.seconds
            while guest.poll() is None and time.monotonic() < deadline:
                if serial.exists() and '[NAVHTTPS30] result=' in serial.read_text(encoding='ascii', errors='replace'):
                    break
                time.sleep(0.5)
            if guest.poll() is None:
                stop_owned_guest(guest, port, name)
        if fixture.poll() is None:
            fixture.wait(timeout=20)
        content = serial.read_text(encoding='ascii', errors='replace') if serial.exists() else ''
        if guest.returncode or fixture.returncode or '[NAVHTTPS30] result=PASS' not in content:
            raise RuntimeError(f'Guest exit {guest.returncode}, fixture exit {fixture.returncode}; inspect evidence')
        verify_transcript(content, fixture_log.read_text(encoding='utf-8'))
        write_json(folder / 'result.json', dict(guest_exit=guest.returncode, fixture_exit=fixture.returncode,
                   reference_chain='PASS', guest='PASS'))
        print('NAVHTTPS31_CHAIN=PASS', flush=True)
        return 0
    finally:
        try:
            if started:
                stop_owned_guest(guest, port, name)
        finally:
            if fixture and fixture.poll() is None:
                fixture.terminate()
                fixture.wait(timeout=10)
            admission(qac, folder, 'cleanup')


if __name__ == '__main__':
    try:
        raise SystemExit(main())
    except (RuntimeError, OSError, subprocess.SubprocessError, ValueError) as exc:
        print(f'NAVHTTPS31_CHAIN=FAIL {exc}', file=sys.stderr)
        raise SystemExit(1)
