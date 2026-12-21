"""Run bounded offline NAVHTTPS30 regressions with isolated outputs."""
import json
import os
import subprocess
import sys
import time

from navhttps31_paths import REPO, ROOT, checked


def main():
    base = checked(ROOT / 'evidence/hosted-recheck', tree=True)
    if base.exists():
        raise SystemExit('Hosted evidence directory already exists; preserve it before rerunning')
    base.mkdir(parents=True)
    temp = checked(ROOT / 'tmp/hosted')
    temp.mkdir(parents=True, exist_ok=True)
    env = os.environ.copy()
    for key in list(env):
        if key.upper() == 'PSMODULEPATH':
            del env[key]
    env.update(TEMP=str(temp), TMP=str(temp), PYTHONDONTWRITEBYTECODE='1',
               NAVHTTPS25_OUTPUT_ROOT=str(base / 'navhttps25'))
    for key in list(env):
        if key.upper().startswith('GXOS_'):
            del env[key]
    py = sys.executable
    ps = ['powershell', '-NoProfile', '-ExecutionPolicy', 'Bypass', '-File']
    jobs = [
        ('roughtime', [py, '-B', '-m', 'unittest', 'discover', '-s', 'tests', '-p', 'test_roughtime*.py', '-v']),
        ('navhttps', [py, '-B', '-m', 'unittest', 'discover', '-s', 'tests', '-p', 'test_navhttps*.py', '-v']),
        ('ed25519', [py, '-B', 'tests/test_ed25519_strict.py']),
        ('https-contract', ps + ['scripts/test-navigator-https-qualification-contract.ps1']),
        ('trust-profile', ps + ['scripts/test-navigator-https-trust-profile.ps1']),
        ('navhttps19', ps + ['scripts/test-navhttps19-name-constraints.ps1', '-BuildDir', str(base / 'navhttps19')]),
        ('navhttps21', ps + ['scripts/test-navhttps21-distrust-after.ps1', '-BuildDir', str(base / 'navhttps21')]),
        ('navhttps23', ps + ['tools/navhttps30_nav23.ps1', '-BuildDir', str(base / 'navhttps23')]),
        ('clock', ps + ['scripts/test-clock-assurance.ps1']),
        ('random', ps + ['scripts/smoke-secure-random-contract.ps1']),
        ('dns', ps + ['scripts/smoke-dns-resolution.ps1']),
        ('udp', ps + ['scripts/smoke-udp-wire-bounds.ps1']),
        ('tcp-ipv4', ps + ['scripts/smoke-tcp-connect-cleanup.ps1']),
    ]
    results = []
    for name, command in jobs:
        print('Running', name, flush=True)
        start = time.monotonic()
        with (base / f'{name}.log').open('wb') as log:
            try:
                result = subprocess.run(command, cwd=REPO, env=env, stdout=log, stderr=subprocess.STDOUT, timeout=900)
                code = result.returncode
            except subprocess.TimeoutExpired:
                code = 124
        results.append(dict(name=name, exit_code=code, seconds=round(time.monotonic() - start, 2)))
        (base / 'results.json').write_text(json.dumps(results, indent=2) + '\n', encoding='utf-8')
        print(name, code, flush=True)
    return int(any(r['exit_code'] for r in results))


if __name__ == '__main__':
    raise SystemExit(main())
