"""Run focused hosted tests with task-local temporary build outputs."""
import json
import os
from pathlib import Path
import subprocess
import sys
import time

from build_output_guard import REPO, check_output

ROOT = REPO / 'out/navhttps33-qualification'


def main():
    folder = check_output(ROOT / 'hosted-final', ROOT, tree=True)
    folder.mkdir(parents=True, exist_ok=False)
    temp = folder / 'tmp'
    temp.mkdir()
    env = dict(os.environ, TEMP=str(temp), TMP=str(temp), PYTHONDONTWRITEBYTECODE='1')
    patterns = ('test_roughtime*.py', 'test_navhttps25_revocation.py',
                'test_navhttps30_guest_fixture.py', 'test_navhttps31_authorization.py',
                'test_navhttps32*.py', 'test_navhttps33*.py')
    results = []
    for index, pattern in enumerate(patterns):
        command = [sys.executable, '-B', '-m', 'unittest', 'discover', '-s', 'tests', '-p', pattern, '-v']
        start = time.monotonic()
        with (folder / f'{index:02d}.log').open('wb') as log:
            proc = subprocess.run(command, cwd=REPO, env=env, stdout=log, stderr=subprocess.STDOUT, timeout=600)
        results.append(dict(pattern=pattern, command=command, exit_code=proc.returncode,
                            seconds=round(time.monotonic() - start, 3)))
    (folder / 'results.json').write_text(json.dumps(results, indent=2) + '\n', encoding='utf-8')
    print(json.dumps(results, indent=2))
    return int(any(r['exit_code'] for r in results))


if __name__ == '__main__':
    raise SystemExit(main())
