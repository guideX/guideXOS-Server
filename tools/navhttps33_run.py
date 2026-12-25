"""Run and verify NAVHTTPS33 guest qualification through QAC."""
import argparse
from datetime import datetime, timedelta, timezone
import json
import math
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
CLOCK_STEP_TOLERANCE_NS = 250_000_000


def evaluate_host_clock(samples, events, qemu_pid, run_start_utc=None, run_end_utc=None,
                        tolerance_ns=CLOCK_STEP_TOLERANCE_NS):
    """Correlate host wall-clock movement and Windows time-change events.

    This does not claim that the host clock is immutable. It distinguishes a
    host adjustment from an adjustment attributed to the QEMU process and
    rejects incomplete or discontinuous host measurements.
    """
    if len(samples) < 3 or not isinstance(qemu_pid, int) or qemu_pid <= 0:
        return dict(valid=False, boundary_passed=False, reason='incomplete-host-evidence')
    normalized = []
    for sample in samples:
        try:
            wall_ns = int(sample['wall_utc_ns'])
            monotonic_ns = int(sample['monotonic_ns'])
            if 'measurement_uncertainty_ns' in sample:
                uncertainty_ns = int(sample['measurement_uncertainty_ns'])
            else:
                wall_resolution = int(sample.get('wall_clock_resolution_ns',
                    math.ceil(time.get_clock_info('time').resolution * 1_000_000_000)))
                monotonic_resolution = int(sample.get('monotonic_clock_resolution_ns',
                    math.ceil(time.get_clock_info('monotonic').resolution * 1_000_000_000)))
                uncertainty_ns = int(sample.get('monotonic_read_uncertainty_ns', 0)) + (wall_resolution + monotonic_resolution + 1) // 2
        except (KeyError, TypeError, ValueError):
            return dict(valid=False, boundary_passed=False, reason='invalid-host-sample')
        if wall_ns <= 0 or monotonic_ns <= 0 or uncertainty_ns < 0:
            return dict(valid=False, boundary_passed=False, reason='invalid-host-sample')
        normalized.append((wall_ns, monotonic_ns, uncertainty_ns))
    if any(normalized[i][1] >= normalized[i + 1][1] for i in range(len(normalized) - 1)):
        return dict(valid=False, boundary_passed=False, reason='nonmonotonic-host-samples')

    wall0, monotonic0, uncertainty0 = normalized[0]
    deviations = []
    raw_deviations = []
    pairwise_uncertainties = []
    for wall, monotonic, uncertainty in normalized[1:]:
        error = (wall - wall0) - (monotonic - monotonic0)
        uncertainty_bound = uncertainty0 + uncertainty
        raw_deviations.append(abs(error))
        pairwise_uncertainties.append(uncertainty_bound)
        deviations.append(max(0, abs(error) - uncertainty_bound))
    max_deviation = max(deviations, default=0)
    raw_max_deviation = max(raw_deviations, default=0)
    step_detected = max_deviation > tolerance_ns

    def parse_time(value):
        if not value:
            return None
        try:
            parsed = datetime.fromisoformat(str(value).replace('Z', '+00:00'))
            return parsed.astimezone(timezone.utc)
        except (TypeError, ValueError):
            return None

    run_start = parse_time(run_start_utc)
    run_end = parse_time(run_end_utc)
    if run_start is None or run_end is None or run_end < run_start:
        return dict(valid=False, boundary_passed=False, reason='invalid-qemu-run-window')
    event_rows = []
    invalid_event_time_count = 0
    for event in events:
        message = str(event.get('message', event.get('Message', '')))
        match = re.search(r'\(PID\s+(\d+)\)', message, re.IGNORECASE)
        pid = int(match.group(1)) if match else None
        event_time = event.get('time_utc', event.get('TimeCreated'))
        when = parse_time(event_time)
        if when is None:
            invalid_event_time_count += 1
        event_rows.append(dict(pid=pid, provider=event.get('provider', event.get('ProviderName')),
                               time_utc=event_time, in_qemu_window=(when is not None and run_start <= when <= run_end)))
    if invalid_event_time_count:
        return dict(valid=False, boundary_passed=False, reason='invalid-windows-event-timestamp',
                    event_count=len(event_rows), invalid_event_time_count=invalid_event_time_count)
    in_window_events = [event for event in event_rows if event['in_qemu_window']]
    qemu_events = [event for event in in_window_events if event['pid'] == qemu_pid]
    unattributed_events = [event for event in in_window_events if event['pid'] is None]
    result = dict(
        valid=True,
        boundary_passed=not qemu_events and not unattributed_events and
                        (not step_detected or bool(in_window_events)),
        qemu_pid=qemu_pid,
        sample_count=len(normalized),
        event_count=len(event_rows),
        invalid_event_time_count=invalid_event_time_count,
        in_window_event_count=len(in_window_events),
        qemu_attributed_event_count=len(qemu_events),
        unattributed_in_window_event_count=len(unattributed_events),
        host_adjustment_observed=bool(in_window_events) or step_detected,
        wall_monotonic_step_detected=step_detected,
        max_wall_monotonic_deviation_ns=raw_max_deviation,
        max_uncertainty_adjusted_deviation_ns=max_deviation,
        max_pairwise_measurement_uncertainty_ns=max(pairwise_uncertainties, default=0),
        measurement_uncertainty_ns=max(x[2] for x in normalized),
        step_detection_tolerance_ns=tolerance_ns,
        events=event_rows,
    )
    if qemu_events:
        result['reason'] = 'windows-attributed-time-change-to-qemu'
    elif unattributed_events:
        result['reason'] = 'host-time-change-event-lacks-process-attribution'
    elif step_detected:
        result['reason'] = ('host-wall-step-attributed-to-other-process' if in_window_events else
                            'host-wall-time-step-exceeded-measurement-tolerance')
    elif in_window_events:
        result['reason'] = 'host-time-change-attributed-to-other-process'
    else:
        result['reason'] = 'no-qemu-attributed-host-clock-change-observed'
    return result


def host_clock_sample():
    monotonic_before = time.monotonic_ns()
    wall = time.time_ns()
    monotonic_after = time.monotonic_ns()
    wall_resolution = math.ceil(time.get_clock_info('time').resolution * 1_000_000_000)
    monotonic_resolution = math.ceil(time.get_clock_info('monotonic').resolution * 1_000_000_000)
    bracket_uncertainty = (monotonic_after - monotonic_before + 1) // 2
    return dict(
        wall_utc_ns=wall,
        monotonic_ns=(monotonic_before + monotonic_after) // 2,
        monotonic_read_uncertainty_ns=bracket_uncertainty,
        wall_clock_resolution_ns=wall_resolution,
        monotonic_clock_resolution_ns=monotonic_resolution,
        measurement_uncertainty_ns=bracket_uncertainty + (wall_resolution + monotonic_resolution + 1) // 2,
    )


def guest_clock_samples_passed(content, required_boots=1):
    samples = re.findall(r'^\[NAVHTTPS32-CLOCK\]([^\r\n]*)$', content, re.MULTILINE)
    if len(samples) < required_boots:
        return False
    for sample in samples:
        fields = dict(re.findall(r'([a-z_]+)=([^\s]+)', sample))
        if fields.get('read') != 'yes':
            return False
        try:
            wall_before = int(fields['wall_before'], 16)
            wall_after = int(fields['wall_after'], 16)
            ticks_before = int(fields['ticks_before'], 16)
            ticks_after = int(fields['ticks_after'], 16)
            rtc_delta = int(fields['rtc_delta'], 16)
            wall_delta = int(fields['wall_delta'], 16)
            tick_seconds = int(fields['tick_seconds'], 16)
        except (KeyError, ValueError):
            return False
        if (ticks_after <= ticks_before or wall_after < wall_before or
                wall_after - wall_before != wall_delta or not 0 <= wall_delta < 86400 or
                not 0 <= rtc_delta < 86400 or tick_seconds <= 0 or
                abs(wall_delta - rtc_delta) > 1 or abs(wall_delta - tick_seconds) > 3):
            return False
    return True


def read_host_clock_events(start_wall_ns, end_wall_ns):
    lower, upper = sorted((start_wall_ns, end_wall_ns))
    start = datetime.fromtimestamp(lower / 1_000_000_000, timezone.utc) - timedelta(seconds=1)
    end = datetime.fromtimestamp(upper / 1_000_000_000, timezone.utc) + timedelta(seconds=1)
    start_text = start.isoformat(timespec='milliseconds')
    end_text = end.isoformat(timespec='milliseconds')
    script = r"""
$ErrorActionPreference = 'Stop'
[Console]::OutputEncoding = [System.Text.UTF8Encoding]::new()
$start = [DateTimeOffset]::Parse('START_UTC').LocalDateTime
$end = [DateTimeOffset]::Parse('END_UTC').LocalDateTime
$rows = @(Get-WinEvent -FilterHashtable @{ LogName='System'; Id=1; StartTime=$start; EndTime=$end } -ErrorAction SilentlyContinue | ForEach-Object {
    [pscustomobject]@{ time_utc=$_.TimeCreated.ToUniversalTime().ToString('o'); id=$_.Id; provider=$_.ProviderName; message=$_.Message }
})
ConvertTo-Json -InputObject $rows -Compress -Depth 3
""".replace('START_UTC', start_text).replace('END_UTC', end_text)
    process = subprocess.run(['powershell', '-NoProfile', '-Command', script], capture_output=True,
                             text=True, encoding='utf-8', errors='replace', timeout=30)
    if process.returncode:
        raise RuntimeError(f'Windows System event query failed: {process.stderr.strip()}')
    payload = json.loads(process.stdout) if process.stdout.strip() else []
    return payload if isinstance(payload, list) else [payload]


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
    if not guest_clock_samples_passed(content, 1):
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
    if 'Managed sessions: 0' not in before['status']['stdout'] or 'Reservations: 0' not in before['list']['stdout'] or 'QEMU processes: 0' not in before['status']['stdout']:
        print('BLOCKED: QAC or QEMU is occupied; foreign sessions were left untouched', folder, flush=True)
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
    host_samples = []
    def record_host_clock():
        sample = host_clock_sample()
        host_samples.append(sample)
        with (folder / 'host-clock-samples.jsonl').open('a', encoding='utf-8') as output:
            output.write(json.dumps(sample, sort_keys=True) + '\n')
            output.flush()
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
        record_host_clock()
        with (folder / 'qac.stdout.log').open('wb') as out, (folder / 'qac.stderr.log').open('wb') as err:
            guest = subprocess.Popen(command, stdout=out, stderr=err, cwd=REPO,
                creationflags=subprocess.CREATE_NEW_PROCESS_GROUP | subprocess.CREATE_NO_WINDOW)
            deadline = time.monotonic() + 1800
            next_census = time.monotonic() + 5
            next_host_sample = time.monotonic() + 0.25
            census_index = 0
            while guest.poll() is None and time.monotonic() < deadline:
                if time.monotonic() >= next_host_sample:
                    record_host_clock()
                    next_host_sample = time.monotonic() + 0.25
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
        record_host_clock()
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
        launched = re.search(r'QAC QEMU launched:.*?pid=(\d+).*?launch_utc=([^\s]+)', qac_log)
        exited = re.search(r'QAC QEMU exited:.*?pid=(\d+).*?exitCode=(-?\d+).*?exit_utc=([^\s]+)', qac_log)
        if not launched or not exited or launched.group(1) != exited.group(1):
            clock_boundary = dict(valid=False, boundary_passed=False, reason='missing-qac-qemu-lifecycle-evidence')
            event_evidence = dict(query_error='QAC QEMU lifecycle could not be verified')
        else:
            try:
                event_rows = read_host_clock_events(host_samples[0]['wall_utc_ns'], host_samples[-1]['wall_utc_ns'])
                event_evidence = dict(run_start_utc=launched.group(2), run_end_utc=exited.group(3), events=event_rows)
                clock_boundary = evaluate_host_clock(host_samples, event_rows, int(launched.group(1)),
                    launched.group(2), exited.group(3))
            except (OSError, RuntimeError, ValueError, json.JSONDecodeError, subprocess.SubprocessError) as error:
                event_evidence = dict(run_start_utc=launched.group(2), run_end_utc=exited.group(3), query_error=str(error))
                clock_boundary = dict(valid=False, boundary_passed=False, reason='host-event-query-failed')
        (folder / 'host-clock-events.json').write_text(json.dumps(event_evidence, indent=2) + '\n', encoding='utf-8')
        (folder / 'host-clock-boundary.json').write_text(json.dumps(clock_boundary, indent=2) + '\n', encoding='utf-8')
        print('Host clock boundary', json.dumps(clock_boundary, sort_keys=True), flush=True)
        if 'degraded' in qac_log.lower():
            print('QAC reported degraded exclusivity; inspect evidence', flush=True)
            return 2
        return 0 if guest.returncode == 0 and args.marker in content and qualification_passed(content, args.reboot) and (
            not args.chain or fixture is not None and fixture.poll() == 0) and (
            not args.reboot or reset_done and content.count(
                '[NAVHTTPS32] case=boot-no-retained-lease result=PASS') >= 2) and (
            clock_boundary['valid'] and clock_boundary['boundary_passed']) else 1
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
