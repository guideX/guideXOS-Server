"""Conservative path checks for NAVHTTPS30 output writers."""
from pathlib import Path
from build_output_guard import check_output

REPO = Path(__file__).resolve().parents[1]
ROOT = REPO / 'out' / 'navhttps30-guest-qualification'


def checked(path, *, tree=False):
    """Require an absolute, non-reparse path inside the dedicated output root."""
    path = Path(path)
    if path == ROOT:
        # Check the root itself using its parent as the containment boundary.
        return check_output(path, ROOT.parent, tree=tree)
    return check_output(path, ROOT, tree=tree)


if __name__ == '__main__':
    checked(ROOT, tree=True)
    print('NAVHTTPS30_PATHS_OK')
