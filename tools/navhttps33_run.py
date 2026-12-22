"""Run and verify NAVHTTPS33 guest qualification through QAC."""
import argparse
import json
from pathlib import Path
import socket
import re
import subprocess
import sys
import time
import uuid

from build_output_guard import REPO, check_output
from navhttps30_guest import QEMU, OVMF, qac_path, stop_owned_guest
from navhttps30_package import sha, pe_info, elf_info

ROOT = REPO / 'out/navhttps33-qualification'


def qualification_passed(content, reboot):
    if re.search(r'\[NAVHTTPS32\][^\r\n]*result=FAIL', content):
        return False
    required = (
        '[NAVHTTPS32] case=insufficient-agreement result=PASS',
        '[NAVHTTPS32] case=production-public-https-disabled result=PASS',
        '[NAVHTTPS32] case=production-crl-time-gate-closed result=PASS',
        '[NAVHTTPS32] case=production-revocation-verdict-fail-closed result=PASS',
        '[NAVHTTPS32] case=rtc-wall-monotonic-consistency result=PASS',
        '[NAVHTTPS32] case=restricted-root-callback-no-sct result=PASS',
        '[NAVHTTPS32] result=PASS',
        '[NAVHTTPS30] result=PASS production_time=disabled public_https=disabled',
        '[NAVHTTPS29-GUEST-A] result=PASS',
        '[NAVHTTPS17-GUEST] tls_time_lease=PASS',
    )
    if any(marker not in content for marker in required):
        return False
    for case in ('crl-good', 'crl-revoked', 'crl-signature', 'crl-scope', 'crl-reasons',
                 'crl-stale', 'crl-future', 'crl-issuer', 'crl-missing',
                 'crl-missing-intermediate', 'crl-duplicate-issuer',
                 'certificate-reason-partition', 'certificate-crl-issuer'):
        if f'[NAVHTTPS32] case={case} result=PASS' not in content:
            return False
    if reboot:
        return ('[NAVHTTPS32] result=PASS' in content and
                '[NAVHTTPS32] active-fixture-lease-before-reset=PASS' in content and
                content.count('[NAVHTTPS32] case=boot-no-retained-lease result=PASS') >= 2)
    return True


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('esp', type=Path)
    parser.add_argument('marker')
    parser.add_argument('--chain', action='store_true')
    parser.add_argument('--https', action='store_true')
    parser.add_argument('--reboot', action='store_true')
    args = parser.parse_args()
    if not args.chain or not args.https:
        parser.error('NAVHTTPS33 requires --chain and --https')
    esp = check_output(args.esp.resolve(), REPO / 'out', tree=True)
    for name in ('kernel.elf', 'ramdisk.img', 'startup.nsh', 'EFI/BOOT/BOOTX64.EFI'):
        if not (esp / name).is_file():
            raise ValueError(f'Missing staged input {name}')
    record_path = esp.parent / 'build.json'
    record = json.loads(record_path.read_text(encoding='utf-8'))
    if record['exit_code'] or record['ordinary'] or Path(record['esp']).resolve() != esp:
        raise ValueError('Expected a successful qualification build record for this ESP')
    files = {n: sha(esp / n) for n in
             ('kernel.elf', 'ramdisk.img', 'startup.nsh', 'EFI/BOOT/BOOTX64.EFI')}
    if (files['kernel.elf'] != record['hashes']['kernel.elf'] or
        files['ramdisk.img'] != '86e8236abcc3f14f085411ff054d13f7c65de27d91569d06d2b51e8f0e0f98dd' or
        files['startup.nsh'] != '770ee22afb0dda892f78cc06a3d2879a146adcd7160ba833ea7cab0a2f2bf47d' or
        files['EFI/BOOT/BOOTX64.EFI'] != '82802425dcf56e4c3a1322247e75023302b800549544c1d9bdbf9f94d8f70afd'):
        raise ValueError('Qualification artifact hash mismatch')
    loader = pe_info(esp / 'EFI/BOOT/BOOTX64.EFI')
    if loader['subsystem'] != 10 or not loader['entry']:
        raise ValueError('Expected genuine x64 UEFI application')
    elf_info(esp / 'kernel.elf')
    folder = check_output(ROOT / ('run-' + uuid.uuid4().hex), ROOT)
    folder.mkdir(parents=True)
    qac = qac_path()
    def status(label):
        result = {}
        for cmd in ('status', 'list'):
            p = subprocess.run([str(qac), cmd], capture_output=True, text=True, timeout=20)
            result[cmd] = dict(code=p.returncode, stdout=p.stdout, stderr=p.stderr)
        (folder / f'qac-{label}.json').write_text(json.dumps(result, indent=2), encoding='utf-8')
        return result
    before = status('before')
    if any(v['code'] for v in before.values()) or 'Coordinator: Online' not in before['status']['stdout'] or any(
            'Recovery: Required' in v['stdout'] or 'RecoveryRequired' in v['stdout'] for v in before.values()):
        print('BLOCKED', folder, flush=True)
        return 2
    with socket.socket() as sock:
        sock.bind(('127.0.0.1', 0))
        port = sock.getsockname()[1]
    name = 'NAVHTTPS33-' + folder.name
    serial = folder / 'serial.log'
    command = [str(qac), 'run', '--project', 'guideXOSServer', '--mode', 'acceptance', '--', str(QEMU),
        '-machine', 'pc', '-m', '1024M', '-vga', 'std', '-display', 'none',
        '-drive', f'if=pflash,format=raw,readonly=on,file={OVMF.as_posix()}',
        '-drive', f'file=fat:rw:{esp.as_posix()},format=raw,if=ide,index=0',
        '-serial', f'file:{serial.as_posix()}', '-no-reboot', '-rtc', 'base=utc,clock=host',
        '-netdev', 'user,id=net0', '-device', 'e1000,netdev=net0',
        '-object', f'filter-dump,id=capture,netdev=net0,file={folder.as_posix()}/network.pcap',
        '-object', 'rng-builtin,id=rng0', '-device', 'virtio-rng-pci,rng=rng0,disable-modern=on,max-bytes=1024,period=1000',
        '-qmp', f'tcp:127.0.0.1:{port},server=on,wait=off', '-name', name]
    if args.reboot:
        if not args.chain or not args.https:
            parser.error('--reboot requires --chain and --https')
        command.remove('-no-reboot')
    (folder / 'inputs.json').write_text(json.dumps(dict(command=command, files=files, loader=loader, build_record_sha256=sha(record_path),
        qemu_sha256=sha(QEMU), firmware_sha256=sha(OVMF)), indent=2), encoding='utf-8')
    print('Evidence', folder, flush=True)
    guest = fixture = None
    servers = []
    reboot_fixture = None
    reset_done = False
    def reset_owned():
        with socket.create_connection(('127.0.0.1', port), timeout=5) as sock:
            with sock.makefile('rwb', buffering=0) as stream:
                json.loads(stream.readline(65536))
                for cmd in ('qmp_capabilities', 'query-name', 'system_reset'):
                    stream.write((json.dumps({'execute': cmd}) + '\n').encode())
                    while True:
                        reply = json.loads(stream.readline(65536))
                        if 'error' in reply:
                            raise RuntimeError(str(reply['error']))
                        if 'return' in reply:
                            if cmd == 'query-name' and reply['return'].get('name') != name:
                                raise RuntimeError('QMP owner mismatch')
                            break
    def start_https():
        for port in (8080, 8443):
            with socket.socket() as s:
                s.bind(('0.0.0.0', port))
        with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as s:
            s.bind(('127.0.0.1', 55353))
        fixtures = REPO / 'scripts/fixtures'
        http = str(REPO / 'scripts/navigator_kernel_http_server.py')
        common = ['--root', str(REPO), '--host', '0.0.0.0', '--http-port', '8080',
                  '--https-port', '8443', '--policy-host', 'prod.guidexos.test',
                  '--policy-wrong-host', 'wrong.guidexos.test',
                  '--public-pilot-host', 'public-pilot.guidexos.test']
        tls = ['--local-tls-cert', str(fixtures / 'navigator-smoke-guidexos.test.crt'),
               '--local-tls-key', str(fixtures / 'navigator-smoke-guidexos.test.key'),
               '--policy-tls-cert', str(fixtures / 'navigator-policy-prod.guidexos.test.crt'),
               '--policy-tls-key', str(fixtures / 'navigator-policy-prod.guidexos.test.key')]
        commands = [ [http, '--port', '8080'] + common,
            [http, '--port', '8443'] + common + tls,
            [str(REPO / 'scripts/navigator_controlled_dns_fixture.py'), '--bind', '127.0.0.1',
             '--port', '55353', '--hostname', 'prod.guidexos.test', '--address', '10.0.2.2'] ]
        for i, cmd in enumerate(commands):
            with (folder / f'server-{i}.log').open('wb') as log:
                servers.append(subprocess.Popen([sys.executable, '-B'] + cmd, cwd=REPO,
                    stdout=log, stderr=subprocess.STDOUT, creationflags=subprocess.CREATE_NO_WINDOW))
    def stop_task():
        if not guest or guest.poll() is not None:
            return
        listing = subprocess.run([str(qac), 'list'], capture_output=True, text=True, timeout=20).stdout
        match = re.search(r'([0-9a-f]{32}) \| guideXOSServer \| acceptance \| Waiting .*?\(PID ' +
                          str(guest.pid) + r'\) \| owner Verified', listing)
        if match:
            subprocess.run([str(qac), 'cancel', match.group(1)], check=True, timeout=20)
            guest.wait(timeout=30)
        else:
            stop_owned_guest(guest, port, name)
    try:
        with (folder / 'qac.stdout.log').open('wb') as out, (folder / 'qac.stderr.log').open('wb') as err:
            guest = subprocess.Popen(command, stdout=out, stderr=err, cwd=REPO,
                creationflags=subprocess.CREATE_NEW_PROCESS_GROUP | subprocess.CREATE_NO_WINDOW)
            deadline = time.monotonic() + 1800
            next_census = time.monotonic() + 5
            census_index = 0
            while guest.poll() is None and time.monotonic() < deadline:
                if time.monotonic() >= next_census:
                    status(f'during-{census_index:03d}')
                    census_index += 1
                    next_census = time.monotonic() + 5
                if (args.chain and fixture is None) or (args.https and not servers):
                    try:
                        with socket.create_connection(('127.0.0.1', port), timeout=0.2):
                            pass
                    except OSError:
                        time.sleep(0.5)
                        continue
                    if args.chain and fixture is None:
                        with (folder / 'fixture.jsonl').open('wb') as fout, (folder / 'fixture.stderr.log').open('wb') as ferr:
                            fixture = subprocess.Popen([sys.executable, '-B', str(REPO / 'tests/roughtime_navhttps30_fixture.py'),
                                '--seconds', '260', '--insufficient-agreement'], cwd=REPO, stdout=fout, stderr=ferr,
                                creationflags=subprocess.CREATE_NO_WINDOW)
                    if args.https and not servers:
                        start_https()
                    deadline = time.monotonic() + 300
                if fixture and fixture.poll() not in (None, 0):
                    print('Fixture exited', fixture.returncode, flush=True)
                    break
                content = serial.read_text(encoding='ascii', errors='replace') if serial.exists() else ''
                if args.reboot and not reset_done and '[NAVHTTPS32] active-fixture-lease-before-reset=PASS' in content:
                    if not fixture or fixture.poll() != 0:
                        raise RuntimeError('First fixture did not complete before reset')
                    with (folder / 'reboot-fixture.jsonl').open('wb') as fout, (folder / 'reboot-fixture.stderr.log').open('wb') as ferr:
                        reboot_fixture = subprocess.Popen([sys.executable, '-B', str(REPO / 'tests/roughtime_navhttps30_fixture.py'),
                            '--seconds', '260', '--insufficient-agreement'], cwd=REPO, stdout=fout, stderr=ferr,
                            creationflags=subprocess.CREATE_NO_WINDOW)
                    reset_owned()
                    reset_done = True
                    continue
                if args.reboot and reset_done and content.count('[NAVHTTPS32] case=boot-no-retained-lease result=PASS') >= 2:
                    print('Observed reboot without retained lease', flush=True)
                    break
                if not args.reboot and args.marker in content:
                    print('Observed marker', args.marker, flush=True)
                    break
                time.sleep(0.5)
            if time.monotonic() >= deadline:
                print('Bounded wait expired', flush=True)
            if guest.poll() is None:
                stop_task()
        content = serial.read_text(encoding='ascii', errors='replace') if serial.exists() else ''
        if args.chain and fixture and fixture.poll() == 0:
            from navhttps30_verify_transcript import verify
            first_boot = content
            if args.reboot:
                marker = '[NAVHTTPS32] case=boot-no-retained-lease result=PASS'
                first, second = content.split(marker, 2)[1:]
                first_boot = marker + first
            verify(first_boot, (folder / 'fixture.jsonl').read_text(encoding='utf-8'))
        qac_log = (folder / 'qac.stderr.log').read_text(encoding='utf-8', errors='replace')
        if 'degraded' in qac_log.lower():
            print('QAC reported degraded exclusivity; inspect evidence', flush=True)
            return 2
        return 0 if guest.returncode == 0 and args.marker in content and qualification_passed(content, args.reboot) and (
            not args.chain or fixture is not None and fixture.poll() == 0) and (
            not args.reboot or reset_done and content.count(
                '[NAVHTTPS32] case=boot-no-retained-lease result=PASS') >= 2) else 1
    finally:
        if guest and guest.poll() is None:
            stop_task()
        if fixture and fixture.poll() is None:
            fixture.terminate()
            fixture.wait(timeout=10)
        if reboot_fixture and reboot_fixture.poll() is None:
            reboot_fixture.terminate()
            reboot_fixture.wait(timeout=10)
        for server in servers:
            if server.poll() is None:
                server.terminate()
                server.wait(timeout=10)
        status('after')


if __name__ == '__main__':
    raise SystemExit(main())
