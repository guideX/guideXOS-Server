"""Run the verified NAVHTTPS30 package through QAC's exclusive FIFO queue."""
import argparse
import json
from pathlib import Path
import re
import shutil
import socket
import subprocess
import sys
import time
import uuid

from build_output_guard import REPO, check_output
from navhttps30_guest import QEMU, OVMF, qac_path, stop_owned_guest
from navhttps30_package import PACKAGE, MANIFEST, sha, verify
from navhttps30_verify_transcript import verify as verify_transcript

ROOT = REPO / 'out/navhttps30-queued-guest-qualification'


def save(path, value):
    check_output(path, ROOT).write_text(json.dumps(value, indent=2) + '\n', encoding='utf-8')


def listing(qac):
    return subprocess.run([str(qac), 'list'], capture_output=True, text=True, timeout=30)


def qmp(port, name, action=None):
    with socket.create_connection(('127.0.0.1', port), timeout=3) as sock:
        with sock.makefile('rwb', buffering=0) as stream:
            json.loads(stream.readline(65536))
            for command in ('qmp_capabilities', 'query-name', *([action] if action else [])):
                stream.write((json.dumps({'execute': command}) + '\n').encode())
                while True:
                    line = stream.readline(65536)
                    if not line:
                        raise RuntimeError('QMP disconnected')
                    reply = json.loads(line)
                    if 'error' in reply:
                        raise RuntimeError(str(reply['error']))
                    if 'return' in reply:
                        if command == 'query-name' and reply['return'].get('name') != name:
                            raise RuntimeError('QMP identity mismatch')
                        break


def own_reservation(text, pid):
    for line in text.splitlines():
        if f'(PID {pid})' in line and 'guideXOSServer' in line:
            match = re.search(r'\b([0-9a-f]{32})\b', line)
            if match:
                return match.group(1), line
    return None, ''


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--wait-seconds', type=int, default=1800)
    parser.add_argument('--seconds', type=int, default=180)
    parser.add_argument('--live-package', action='store_true')
    args = parser.parse_args()
    if not 30 <= args.wait_seconds <= 86400 or not 30 <= args.seconds <= 280:
        parser.error('invalid wait or runtime bound')
    check_output(ROOT, ROOT.parent, tree=True)
    folder = check_output(ROOT / uuid.uuid4().hex, ROOT)
    folder.mkdir(parents=True)
    print('Evidence:', folder, flush=True)
    if args.live_package:
        import navhttps30_live_package as live_package
        live_package.verify()
        package_esp, manifest = live_package.ESP, live_package.RECORD
    else:
        failures = verify()
        if failures:
            raise RuntimeError('Package verification failed: ' + repr(failures))
        package_esp, manifest = PACKAGE / 'ESP', MANIFEST
    esp = check_output(folder / 'ESP', ROOT, tree=True)
    shutil.copytree(package_esp, esp)
    files = {p.relative_to(esp).as_posix(): sha(p) for p in esp.rglob('*') if p.is_file()}
    source = {p.relative_to(package_esp).as_posix(): sha(p)
              for p in package_esp.rglob('*') if p.is_file()}
    if files != source:
        raise RuntimeError('Staged ESP differs from verified package')
    save(folder / 'identity.json', dict(manifest_sha256=sha(manifest), files=files,
         qemu_sha256=sha(QEMU), firmware_sha256=sha(OVMF)))
    qac = qac_path()
    before = listing(qac)
    save(folder / 'qac-before.json', dict(exit_code=before.returncode, stdout=before.stdout, stderr=before.stderr))
    if (before.returncode or 'Coordinator: Online' not in before.stdout or
            'Recovery: Required' in before.stdout or 'Coordinator warning:' in before.stdout or
            ' | foreign' in before.stdout or ' | Degraded |' in before.stdout or ' | Blocked |' in before.stdout):
        raise RuntimeError('QAC reports an unsafe admission state')
    with socket.socket() as sock:
        sock.bind(('127.0.0.1', 0))
        port = sock.getsockname()[1]
    name = 'NAVHTTPS30-' + folder.name
    serial = folder / 'guest-serial.log'
    fixture_log = folder / 'fixture.jsonl'
    command = [str(qac), 'run', '--project', 'guideXOSServer', '--mode', 'acceptance', '--', str(QEMU),
        '-S', '-machine', 'pc', '-m', '1024M', '-vga', 'std', '-display', 'none',
        '-drive', f'if=pflash,format=raw,readonly=on,file={OVMF.as_posix()}',
        '-drive', f'file=fat:rw:{esp.as_posix()},format=raw,if=ide,index=0',
        '-serial', f'file:{serial.as_posix()}', '-no-reboot', '-rtc', 'base=utc,clock=host',
        '-netdev', 'user,id=net0', '-device', 'e1000,netdev=net0',
        '-object', f'filter-dump,id=capture,netdev=net0,file={folder.as_posix()}/network.pcap',
        '-object', 'rng-builtin,id=rng0', '-device', 'virtio-rng-pci,rng=rng0,disable-modern=on,max-bytes=1024,period=1000',
        '-qmp', f'tcp:127.0.0.1:{port},server=on,wait=off', '-name', name]
    save(folder / 'command.json', command)
    guest = fixture = None
    reservation = None
    resumed = False
    try:
        with (folder / 'qac.stdout.log').open('wb') as out, (folder / 'qac.stderr.log').open('wb') as err:
            guest = subprocess.Popen(command, cwd=REPO, stdout=out, stderr=err,
                creationflags=subprocess.CREATE_NEW_PROCESS_GROUP | subprocess.CREATE_NO_WINDOW)
            deadline = time.monotonic() + args.wait_seconds
            last = None
            while guest.poll() is None and time.monotonic() < deadline:
                state = listing(qac)
                rid, line = own_reservation(state.stdout, guest.pid)
                if state.stdout != last:
                    with (folder / 'qac-admission.log').open('a', encoding='utf-8') as log:
                        log.write(time.strftime('%Y-%m-%d %H:%M:%S') + '\n' + state.stdout + '\n')
                    last = state.stdout
                if rid:
                    reservation = rid
                if rid and ' | Running |' in line and 'owner Verified' in line:
                    try:
                        qmp(port, name)
                        break
                    except (OSError, ValueError, RuntimeError):
                        pass
                time.sleep(1)
            else:
                raise RuntimeError('QAC admission failed or timed out')
            save(folder / 'admission.json', dict(reservation=reservation, owner_pid=guest.pid, state=line))
            print('Exclusive reservation:', reservation, flush=True)
            with fixture_log.open('wb') as fout, (folder / 'fixture.stderr.log').open('wb') as ferr:
                fixture = subprocess.Popen([sys.executable, '-B', str(REPO / 'tests/roughtime_navhttps30_fixture.py'),
                    '--seconds', str(args.seconds + 15)], cwd=REPO, stdout=fout, stderr=ferr,
                    creationflags=subprocess.CREATE_NO_WINDOW)
            ready = time.monotonic() + 10
            while time.monotonic() < ready and fixture.poll() is None:
                if '"event": "ready"' in fixture_log.read_text(encoding='utf-8'):
                    break
                time.sleep(0.1)
            else:
                raise RuntimeError('Fixture did not become ready')
            qmp(port, name, 'cont')
            resumed = True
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
            raise RuntimeError(f'Guest exit {guest.returncode}, fixture exit {fixture.returncode}; inspect {folder}')
        verify_transcript(content, fixture_log.read_text(encoding='utf-8'))
        live_evidence = None
        if args.live_package:
            from navhttps30_verify_live import verify as verify_live
            live_evidence = verify_live(content)
            save(folder / 'live-verification.json', live_evidence)
        save(folder / 'result.json', dict(guest_exit=guest.returncode, fixture_exit=fixture.returncode,
             reservation=reservation, reference_chain='PASS', guest='PASS',
             live_chain='PASS' if live_evidence else 'NOT RUN'))
        print('NAVHTTPS30_GUEST=PASS', flush=True)
    finally:
        if guest and guest.poll() is None:
            state = listing(qac)
            rid, line = own_reservation(state.stdout, guest.pid)
            if rid and (' | Waiting |' in line or ' | Queued |' in line or ' | Blocked |' in line):
                subprocess.run([str(qac), 'cancel', rid], capture_output=True, text=True, timeout=30)
                guest.wait(timeout=30)
            elif resumed or rid:
                stop_owned_guest(guest, port, name)
        if fixture and fixture.poll() is None:
            fixture.terminate()
            fixture.wait(timeout=10)
        after = listing(qac)
        rid, _ = own_reservation(after.stdout, guest.pid) if guest else (None, '')
        save(folder / 'qac-after.json', dict(exit_code=after.returncode, stdout=after.stdout,
             stderr=after.stderr, own_reservation_remaining=rid))
        if rid:
            raise RuntimeError('Own reservation has not been released')


if __name__ == '__main__':
    try:
        main()
    except (RuntimeError, OSError, subprocess.SubprocessError, ValueError) as exc:
        print('NAVHTTPS30_GUEST=FAIL', exc, file=sys.stderr)
        raise SystemExit(1)
