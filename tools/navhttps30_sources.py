"""Record the actual kernel dependency and loader inputs for NAVHTTPS30."""
import argparse
import hashlib
import json
from pathlib import Path
import re

from navhttps30_paths import REPO, ROOT, checked

RECORD = ROOT / 'evidence/source-inputs.json'


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def inputs():
    paths = set()
    for profile in ('ordinary', 'qualification'):
        obj = checked(ROOT / 'build' / profile / 'obj', tree=True)
        dependencies = list(obj.rglob('*.d'))
        if not dependencies:
            raise ValueError(f'No {profile} dependency files')
        for dep in dependencies:
            first_rule = re.sub(r'\\\r?\n', ' ', dep.read_text(encoding='utf-8')).splitlines()[0]
            # GNU make's target separator is followed by whitespace.
            rhs = re.split(r':\s+', first_rule, maxsplit=1)
            if len(rhs) != 2:
                raise ValueError(f'Invalid dependency rule: {dep}')
            for name in re.findall(r'(?:\\ |[^\s])+', rhs[1]):
                p = (REPO / 'kernel' / name.replace('\\ ', ' ')).resolve()
                if REPO not in p.parents or not p.is_file():
                    raise ValueError(f'Dependency outside repository or missing: {p}')
                paths.add(p)
    for p in (REPO / 'guideXOSBootLoader').rglob('*'):
        if p.is_file() and p.suffix.lower() in ('.cpp', '.h', '.asm', '.vcxproj'):
            paths.add(p)
    for name in ('kernel/Makefile', 'kernel/arch/amd64/Makefile.arch',
                 'tools/build_output_guard.py', 'tools/navhttps30_build.py',
                 'tools/navhttps30_paths.py', 'tools/navhttps30_sources.py', 'tools/navhttps30_package.py',
                 'scripts/generate-wallpaper-pack.ps1',
                 'assets/time/roughtime-source-policy-candidate-navhttps29-v1.json',
                 'tests/roughtime_navhttps30_fixture.py', 'tests/test_roughtime_v1.py',
                 'tests/test_roughtime_portable.py', 'tools/roughtime_v1.py',
                 'scripts/fixtures/navigator-validated-root-ca-bundle.pem'):
        paths.add(REPO / name)
    return [dict(path=p.relative_to(REPO).as_posix(), size=p.stat().st_size, sha256=digest(p))
            for p in sorted(paths)]


def verify():
    record = json.loads(RECORD.read_text(encoding='utf-8'))
    current = inputs()
    if record.get('files') != current:
        raise ValueError('Source inputs changed since the recorded build')


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('action', choices=('record', 'verify'))
    args = parser.parse_args()
    if args.action == 'record':
        p = checked(RECORD)
        p.parent.mkdir(parents=True, exist_ok=True)
        if p.exists():
            raise SystemExit('Source record already exists; preserve it before recording again')
        p.write_text(json.dumps(dict(schema='guidexos.navhttps30.source-inputs.v1', files=inputs()),
                                indent=2) + '\n', encoding='utf-8')
    else:
        verify()
    print('NAVHTTPS30_SOURCE_INPUTS=PASS')
