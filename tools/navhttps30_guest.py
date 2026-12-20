"""Run the verified NAVHTTPS30 package through exclusive QAC admission."""
import argparse
import json
import os
from pathlib import Path
import shutil
import signal
import socket
import subprocess
import sys
import time
import uuid

from navhttps30_paths import REPO, ROOT, checked
from navhttps30_package import PACKAGE, verify, sha
from navhttps30_verify_transcript import verify as verify_transcript

DEFAULT_QAC = Path('D:/dev/QAC/src/GuideXOS.QAC.Cli/bin/Debug/net10.0-windows/GuideXOS.QAC.Cli.exe')
QEMU = Path('C:/Program Files/qemu/qemu-system-x86_64.exe')
OVMF = Path('C:/Program Files/qemu/share/edk2-x86_64-code.fd')


def qac_path():
    candidate = Path(os.environ.get('GUIDEXOS_QAC_CLI') or shutil.which('qac.exe') or DEFAULT_QAC)
    if not candidate.is_file():
        raise RuntimeError('QAC CLI unavailable')
    return candidate.resolve()


def qemu_owners():
    command = ("Get-CimInstance Win32_Process -Filter \"Name LIKE 'qemu-system-%.exe'\" "
               "| Select-Object ProcessId,ParentProcessId,Name,CommandLine | ConvertTo-Json -Compress")
    result = subprocess.run(['powershell', '-NoProfile', '-Command', command], capture_output=True,
                            text=True, timeout=20, check=True)
    owners = json.loads(result.stdout) if result.stdout.strip() else []
    return owners if isinstance(owners, list) else [owners]


def qmp_quit(port, expected_name):
    with socket.create_connection(('127.0.0.1', port), timeout=3) as sock:
        with sock.makefile('rwb', buffering=0) as stream:
            json.loads(stream.readline(65536))
            for command in ('qmp_capabilities', 'query-name', 'quit'):
                stream.write((json.dumps({'execute': command}) + '\n').encode())
                while True:
                    line = stream.readline(65536)
                    if not line:
                        raise RuntimeError('QMP connection closed')
                    reply = json.loads(line)
                    if 'error' in reply:
                        raise RuntimeError(f'QMP {command}: {reply["error"]}')
                    if 'return' in reply:
                        if command == 'query-name' and reply['return'].get('name') != expected_name:
                            raise RuntimeError('QMP endpoint belongs to another guest')
                        break


def stop_owned_guest(guest, port, name):
    if not guest or guest.poll() is not None:
        return
    try:
        qmp_quit(port, name)
    except (OSError, RuntimeError, ValueError):
        # Only stop a QEMU with this run's unique name. Never send commands
        # to an unverified QMP endpoint or stop a foreign guest.
        owners = qemu_owners()
        owned = [p for p in owners if name in (p.get('CommandLine') or '')]
        if owned:
            script = ("Get-CimInstance Win32_Process -Filter \"Name LIKE 'qemu-system-%.exe'\" | "
                      "Where-Object { $_.CommandLine -and $_.CommandLine.Contains('" + name + "') } | "
                      "ForEach-Object { Stop-Process -Id $_.ProcessId -Force -ErrorAction Stop }")
            subprocess.run(['powershell', '-NoProfile', '-Command', script], check=True, timeout=15)
        else:
            guest.send_signal(signal.CTRL_BREAK_EVENT)
    guest.wait(timeout=30)


def prepare_qac_input():
    """Create or verify the task-owned QAC input before checking admission."""
    source = PACKAGE / 'ESP'
    target = checked(ROOT / 'qac-input/ESP', tree=True)
    if not target.exists():
        target.parent.mkdir(parents=True, exist_ok=True)
        shutil.copytree(source, target)
    expected = {p.relative_to(source).as_posix(): sha(p) for p in source.rglob('*') if p.is_file()}
    actual = {p.relative_to(target).as_posix(): sha(p) for p in target.rglob('*') if p.is_file()}
    if actual != expected:
        raise RuntimeError('QAC input differs from the verified ESP')
    evidence = checked(ROOT / 'evidence/qac-input-verification.json')
    evidence.write_text(json.dumps(dict(input=str(target), files=actual), indent=2) + '\n', encoding='utf-8')
    return target


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--seconds', type=int, default=180)
    args = parser.parse_args()
    if not 30 <= args.seconds <= 280:
        parser.error('seconds must be 30–280')
    checked(ROOT, tree=True)
    evidence = checked(ROOT / 'evidence')
    evidence.mkdir(parents=True, exist_ok=True)
    failures = verify()
    if failures:
        print('\n'.join(f'INVALID {item}' for item in failures))
        return 1
    esp = prepare_qac_input()
    qac = qac_path()
    status = subprocess.run([str(qac), 'status'], capture_output=True, text=True, timeout=20)
    listing = subprocess.run([str(qac), 'list'], capture_output=True, text=True, timeout=20)
    status_text = status.stdout + status.stderr + '\n' + listing.stdout + listing.stderr
    (evidence / 'qac-preflight.log').write_text(status_text, encoding='utf-8')
    owners = qemu_owners()
    # Recovery and any existing reservation require its owner to resolve it.
    if (status.returncode or listing.returncode or 'Coordinator: Online' not in status_text or
            'Recovery: Required' in status_text or 'Reservations: 0' not in listing.stdout or owners):
        print('NAVHTTPS30_QAC=BLOCKED; existing ownership or coordinator state preserved')
        return 2
    if not QEMU.is_file() or not OVMF.is_file():
        raise RuntimeError('QEMU or OVMF unavailable')
    run_dir = checked(ROOT / 'guest-serial' / uuid.uuid4().hex)
    guest_name = f'NAVHTTPS30-{run_dir.name}'
    run_dir.mkdir(parents=True)
    serial = run_dir / 'guest-serial.log'
    fixture_log = run_dir / 'fixture.jsonl'
    with socket.socket() as port_socket:
        port_socket.bind(('127.0.0.1', 0))
        port = port_socket.getsockname()[1]
    fixture = guest = None
    try:
        with fixture_log.open('wb') as out, (run_dir / 'fixture.stderr.log').open('wb') as err:
            fixture = subprocess.Popen([sys.executable, '-B', str(REPO / INPUT_FIXTURE), '--seconds', str(args.seconds + 15)],
                                       cwd=REPO, stdout=out, stderr=err, creationflags=subprocess.CREATE_NO_WINDOW)
        deadline = time.monotonic() + 10
        while time.monotonic() < deadline:
            if fixture.poll() is not None:
                raise RuntimeError('Fixture exited before readiness')
            if '"event": "ready"' in fixture_log.read_text(encoding='utf-8'):
                break
            time.sleep(0.1)
        else:
            raise RuntimeError('Fixture readiness timeout')
        # Recheck immediately before requesting QAC. QAC itself arbitrates races.
        last = subprocess.run([str(qac), 'status'], capture_output=True, text=True, timeout=20)
        if last.returncode or 'Recovery: Required' in last.stdout or qemu_owners():
            raise RuntimeError('QAC ownership changed before admission')
        command = [str(qac), 'run', '--project', 'guideXOSServer', '--mode', 'acceptance', '--', str(QEMU),
                   '-machine', 'pc', '-m', '1024M', '-vga', 'std', '-display', 'none',
                   '-drive', f'if=pflash,format=raw,readonly=on,file={OVMF.as_posix()}',
                   '-drive', f'file=fat:ro:{esp.as_posix()},format=raw,if=ide,index=0',
                   '-serial', f'file:{serial.as_posix()}', '-no-reboot', '-rtc', 'base=utc,clock=host',
                   '-netdev', 'user,id=net0', '-device', 'e1000,netdev=net0',
                   '-object', 'rng-builtin,id=rng0', '-device', 'virtio-rng-pci,rng=rng0,disable-modern=on,max-bytes=1024,period=1000',
                   '-qmp', f'tcp:127.0.0.1:{port},server=on,wait=off', '-name', guest_name]
        with (run_dir / 'qac.stdout.log').open('wb') as out, (run_dir / 'qac.stderr.log').open('wb') as err:
            guest = subprocess.Popen(command, cwd=REPO, stdout=out, stderr=err,
                                     creationflags=subprocess.CREATE_NEW_PROCESS_GROUP | subprocess.CREATE_NO_WINDOW)
            deadline = time.monotonic() + args.seconds
            while guest.poll() is None and time.monotonic() < deadline:
                if serial.exists():
                    content = serial.read_text(encoding='ascii', errors='replace')
                    if '[NAVHTTPS30] result=' in content:
                        break
                time.sleep(0.5)
            if guest.poll() is None:
                stop_owned_guest(guest, port, guest_name)
        if fixture.poll() is None:
            fixture.wait(timeout=5)
        content = serial.read_text(encoding='ascii', errors='replace') if serial.exists() else ''
        if guest.returncode != 0 or fixture.returncode != 0 or '[NAVHTTPS30] result=PASS' not in content:
            raise RuntimeError(f'Guest or fixture failed; evidence: {run_dir}')
        verify_transcript(content, fixture_log.read_text(encoding='utf-8'))
        print(f'NAVHTTPS30_GUEST=PASS evidence={run_dir}')
        return 0
    finally:
        try:
            stop_owned_guest(guest, port, guest_name)
        finally:
            if fixture and fixture.poll() is None:
                fixture.terminate()
                fixture.wait(timeout=10)


INPUT_FIXTURE = 'tests/roughtime_navhttps30_fixture.py'

if __name__ == '__main__':
    try:
        raise SystemExit(main())
    except (RuntimeError, OSError, subprocess.SubprocessError, ValueError) as exc:
        print(f'NAVHTTPS30_GUEST=FAIL {exc}', file=sys.stderr)
        raise SystemExit(1)
