"""Build isolated NAVHTTPS33 images using the NAVHTTPS32 qualification profile."""
import json
import argparse
import os
import shutil
import subprocess
import uuid

from build_output_guard import REPO, check_output
from navhttps30_package import PACKAGE, sha
from navhttps31_build import FLAGS

ROOT = REPO / 'out/navhttps33-qualification'


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--resume', help='Existing task-owned n32 build directory name')
    parser.add_argument('--ordinary', action='store_true')
    args = parser.parse_args()
    import re
    if args.resume and not re.fullmatch(r'n33-[0-9a-f]{8}', args.resume):
        parser.error('Invalid build directory name')
    base = check_output(REPO / 'out' / (args.resume or 'n33-' + uuid.uuid4().hex[:8]), REPO / 'out', tree=True)
    if args.resume and not (ROOT / ('build-' + base.name) / 'build.json').is_file():
        parser.error('No prior task build record')
    (base / 'bin').mkdir(parents=True, exist_ok=True)
    evidence = check_output(ROOT / ('build-' + base.name + ('-retry-' + uuid.uuid4().hex[:8] if args.resume else '')), ROOT)
    evidence.mkdir(parents=True)
    temp = evidence / 'tmp'
    temp.mkdir()
    env = {k: v for k, v in os.environ.items() if not k.upper().startswith(
        ('GXOS_', 'MAKE', 'GNUMAKE', 'MFLAGS', 'GCC_', 'CL_')) and k.upper() not in
        ('CFLAGS', 'CXXFLAGS', 'CPPFLAGS', 'LDFLAGS', 'CL', '_CL_', 'LINK', '_LINK_', 'LIBPATH', 'INCLUDE')}
    env.update(TEMP=str(temp), TMP=str(temp), PYTHONDONTWRITEBYTECODE='1', NAVHTTPS32_LINK_RESPONSE='1')
    relative = '../out/' + base.name
    command = [shutil.which('mingw32-make') or 'mingw32-make', '-j', '8', 'SHELL=cmd.exe', 'ARCH=amd64',
        'BUILD_DIR=' + relative, 'OBJ_DIR=' + relative + '/obj', 'BIN_DIR=' + relative + '/bin',
        'KERNEL_PE=' + relative + '/bin/kernel.pe', 'KERNEL=' + relative + '/bin/kernel.elf',
        'EXTRA_CFLAGS=' + ('' if args.ordinary else FLAGS + ' -DGXOS_NAVHTTPS32_GUEST_QUALIFICATION_ACTIVE')]
    print('Build evidence', evidence, flush=True)
    with (evidence / 'build.log').open('wb') as log:
        result = subprocess.run(command, cwd=REPO / 'kernel', env=env, stdout=log, stderr=subprocess.STDOUT)
    record = dict(command=command, exit_code=result.returncode, ordinary=args.ordinary,
                  head=subprocess.check_output(['git', 'rev-parse', 'HEAD'], cwd=REPO, text=True).strip())
    if result.returncode == 0:
        record['hashes'] = {n: sha(base / 'bin' / n) for n in ('kernel.elf', 'kernel.pe', 'kernel-link.rsp')}
        if not args.ordinary:
            esp = evidence / 'ESP'
            shutil.copytree(PACKAGE / 'ESP', esp)
            shutil.copy2(base / 'bin/kernel.elf', esp / 'kernel.elf')
            record['esp'] = str(esp)
            record['ramdisk_sha256'] = sha(esp / 'ramdisk.img')
            record['efi_sha256'] = sha(esp / 'EFI/BOOT/BOOTX64.EFI')
    (evidence / 'build.json').write_text(json.dumps(record, indent=2) + '\n', encoding='utf-8')
    return result.returncode


if __name__ == '__main__':
    raise SystemExit(main())
