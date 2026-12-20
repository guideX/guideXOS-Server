"""Check isolated kernel linkage, imports, and native undefined symbols."""
import json
from pathlib import Path
import shutil
import subprocess

from navhttps30_paths import REPO, ROOT, checked
from navhttps30_package import pe_info, elf_info, sha


def main():
    nm = shutil.which('nm') or 'C:/mingw64/bin/nm.exe'
    objdump = shutil.which('objdump') or 'C:/mingw64/bin/objdump.exe'
    baseline = REPO / 'out/navhttps29-recheck-20261218'
    results = {}
    for profile in ('ordinary', 'qualification'):
        root = checked(ROOT / 'build' / profile / 'bin', tree=True)
        elf, pe = root / 'kernel.elf', root / 'kernel.pe'
        symbols = subprocess.check_output([nm, '-C', str(pe)], text=True, errors='replace')
        undefined = set(subprocess.check_output([nm, '-u', str(elf)], text=True).splitlines())
        old = baseline / profile / 'bin/kernel.elf'
        prior = set(subprocess.check_output([nm, '-u', str(old)], text=True).splitlines())
        sections = subprocess.check_output([objdump, '-h', str(elf)], text=True, errors='replace')
        info = pe_info(pe)
        coordinator = 'kernel::roughtime::acquire_chained_measurement(' in symbols
        guest = 'gxos_navhttps30_guest_checks' in symbols
        if not coordinator or guest != (profile == 'qualification'):
            raise ValueError(f'{profile}: unexpected coordinator or guest linkage')
        if any(a or b for a, b in info['imports']) or undefined != prior:
            raise ValueError(f'{profile}: unexpected imports or native undefined symbols')
        results[profile] = dict(elf_sha256=sha(elf), pe_sha256=sha(pe), elf=elf_info(elf),
            pe=info, coordinator_linked=coordinator, guest_checks_linked=guest,
            undefined_count=len(undefined), undefined_symbols=sorted(undefined), new_undefined=[],
            section_headers=sections)
    target = checked(ROOT / 'evidence/binary-check.json')
    target.write_text(json.dumps(results, indent=2) + '\n', encoding='utf-8')
    print('NAVHTTPS30_BINARY_CHECK=PASS')


if __name__ == '__main__':
    main()
