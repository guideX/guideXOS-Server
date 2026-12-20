"""Reject build outputs outside this repository or through reparse points."""
import os
from pathlib import Path
import stat
import sys

REPO = Path(__file__).resolve().parents[1]


def check_output(path, root, *, tree=False):
    p = Path(os.path.abspath(path))
    if p == root or root not in p.parents:
        raise ValueError(f'Output must be below {root}: {p}')
    for part in reversed((p, *p.parents)):
        try:
            info = part.lstat()
        except FileNotFoundError:
            continue
        if stat.S_ISLNK(info.st_mode) or getattr(info, 'st_file_attributes', 0) & 0x400:
            raise ValueError(f'Reparse point is forbidden: {part}')
    if p.resolve() != p:
        raise ValueError(f'Output resolves elsewhere: {p}')
    if tree and p.exists():
        for base, dirs, files in os.walk(p, followlinks=False):
            for name in dirs + files:
                child = Path(base) / name
                info = child.lstat()
                if stat.S_ISLNK(info.st_mode) or getattr(info, 'st_file_attributes', 0) & 0x400:
                    raise ValueError(f'Reparse point in output tree: {child}')
    return p


if __name__ == '__main__':
    args = sys.argv[1:]
    build = bool(args and args[0] == '--build')
    if build:
        args.pop(0)
    if not args:
        raise SystemExit('Expected a build output directory')
    base = check_output(args[0], REPO, tree=True)
    if build and not any(root in base.parents or base == root
                         for root in (REPO / 'out', REPO / 'build', REPO / 'kernel/build')):
        raise ValueError(f'Build directory is outside the repository output areas: {base}')
    for arg in args[1:]:
        check_output(arg, base)
    print('BUILD_OUTPUT_PATHS_OK')
