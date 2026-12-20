"""Read-only inventory of the December 13 external object overwrite."""
import csv
import hashlib
import json
from pathlib import Path
from navhttps30_paths import ROOT, REPO, checked


def digest(p):
    h = hashlib.sha256()
    with p.open('rb') as f:
        for block in iter(lambda: f.read(1024 * 1024), b''):
            h.update(block)
    return h.hexdigest()


def main():
    out = checked(ROOT / 'evidence', tree=True)
    out.mkdir(parents=True, exist_ok=True)
    external = Path('D:/obj')
    rows = []
    for p in sorted(external.rglob('*')):
        if not p.is_file() or p.suffix.lower() not in ('.o', '.d'):
            continue
        s = p.stat()
        # The incident was a 09:25–09:26 local-time compilation on this host.
        from datetime import datetime
        stamp = datetime.fromtimestamp(s.st_mtime)
        if stamp.strftime('%Y-%m-%d %H:%M') not in ('2026-12-13 09:25', '2026-12-13 09:26'):
            continue
        rows.append(dict(path=str(p), size=s.st_size, sha256=digest(p),
                         modified_utc=datetime.utcfromtimestamp(s.st_mtime).isoformat() + 'Z'))
    with (out / 'external-obj-inventory.csv').open('w', newline='', encoding='utf-8') as f:
        writer = csv.DictWriter(f, fieldnames=['path', 'size', 'sha256', 'modified_utc'])
        writer.writeheader()
        writer.writerows(rows)
    bins = []
    for p in sorted(Path('D:/bin').rglob('*')):
        if p.is_file():
            s = p.stat()
            bins.append(dict(path=str(p), size=s.st_size, sha256=digest(p),
                             modified_utc=datetime.utcfromtimestamp(s.st_mtime).isoformat() + 'Z'))
    (out / 'external-bin-inventory.json').write_text(json.dumps(bins, indent=2) + '\n', encoding='utf-8')
    print(f'Inventoried {len(rows)} incident-window files and {len(bins)} downstream outputs')
    if len(rows) != 180:
        raise SystemExit('Incident count differs from NAVHTTPS29; inspect before building')


if __name__ == '__main__':
    main()
