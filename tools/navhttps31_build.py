"""Build NAVHTTPS30 AMD64 profiles and the UEFI loader in fixed output paths."""
import argparse
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
import time

from navhttps31_paths import REPO, ROOT, checked

FLAGS = ('-DGXOS_NAVIGATOR_HTTP_SMOKE_ACTIVE '
         '-DGXOS_NAVIGATOR_TLS_CAPABILITY_CONTRACT_NEGATIVE_TEST_ACTIVE '
         '-DGXOS_KERNEL_TEXT_WRITE_GUARD '
         '-DGXOS_NAVHTTPS13_GUEST_QUALIFICATION_ACTIVE '
         '-DGXOS_NAVHTTPS15_GUEST_QUALIFICATION_ACTIVE '
         '-DGXOS_NAVHTTPS16_GUEST_QUALIFICATION_ACTIVE '
         '-DGXOS_NAVHTTPS17_GUEST_QUALIFICATION_ACTIVE '
         '-DGXOS_NAVHTTPS29_GUEST_QUALIFICATION_ACTIVE '
         '-DGXOS_NAVHTTPS30_GUEST_QUALIFICATION_ACTIVE')


def build_environment():
    env = os.environ.copy()
    for key in list(env):
        if (key.upper().startswith(('GXOS_', 'GNUMAKE', 'MAKE', 'MFLAGS', 'GCC_', 'CL_'))
                or key.upper() in ('CFLAGS', 'CXXFLAGS', 'CPPFLAGS', 'LDFLAGS', 'CL', '_CL_',
                                   'LINK', '_LINK_', 'LIBPATH', 'INCLUDE')):
            env.pop(key)
    temp = checked(ROOT / 'tmp', tree=True)
    temp.mkdir(parents=True, exist_ok=True)
    env.update(TEMP=str(temp), TMP=str(temp), PYTHONDONTWRITEBYTECODE='1')
    return env


def run(command, cwd, log, env):
    log = checked(log)
    log.parent.mkdir(parents=True, exist_ok=True)
    print('Running', command[0], 'log', log, flush=True)
    with log.open('wb') as output:
        proc = subprocess.run(command, cwd=cwd, env=env, stdout=output, stderr=subprocess.STDOUT)
    if proc.returncode:
        print(log.read_text(errors='replace')[-6000:], file=sys.stderr)
        raise SystemExit(f'Build failed ({proc.returncode}): {log}')


def build_kernel(profile, env):
    if profile not in ('ordinary', 'qualification'):
        raise ValueError('Unknown build profile')
    base = f'../out/navhttps31-time-authorization/build/{profile}'
    checked(REPO / 'kernel' / base, tree=True).mkdir(parents=True, exist_ok=True)
    make = shutil.which('mingw32-make') or shutil.which('gmake')
    if not make:
        raise SystemExit('GNU make for Windows is required')
    args = [make, '-j', '8', 'SHELL=cmd.exe', 'ARCH=amd64',
            f'BUILD_DIR={base}', f'OBJ_DIR={base}/obj', f'BIN_DIR={base}/bin',
            f'KERNEL_PE={base}/bin/kernel.pe', f'KERNEL={base}/bin/kernel.elf',
            'EXTRA_CFLAGS=' + (FLAGS if profile == 'qualification' else '')]
    run(args, REPO / 'kernel', ROOT / 'evidence' / f'{profile}-build.log', env)
    for name in ('kernel.pe', 'kernel.elf'):
        if not checked(ROOT / 'build' / profile / 'bin' / name).is_file():
            raise SystemExit(f'Missing {profile} {name}')


def build_loader(env):
    msbuild = shutil.which('MSBuild')
    if not msbuild:
        candidate = Path('C:/Program Files/Microsoft Visual Studio/18/Community/MSBuild/Current/Bin/MSBuild.exe')
        if candidate.is_file():
            msbuild = str(candidate)
    if not msbuild:
        raise SystemExit('MSBuild is required for the accepted UEFI loader project')
    base = checked(ROOT / 'build' / 'loader', tree=True)
    for child in ('bin', 'obj'):
        checked(base / child).mkdir(parents=True, exist_ok=True)
    args = [msbuild, str(REPO / 'guideXOSBootLoader/guideXOSBootLoader.vcxproj'),
            '/nologo', '/m:1', '/nr:false', '/p:Configuration=Release', '/p:Platform=x64',
            '/p:Navhttps30Isolated=true',
            f'/p:OutDir={base.as_posix()}/bin/', f'/p:IntDir={base.as_posix()}/obj/']
    run(args, REPO, ROOT / 'evidence' / 'loader-build.log', env)
    if not checked(base / 'bin/guideXOSBootLoader.exe').is_file():
        raise SystemExit('MSBuild did not produce the UEFI loader')


def build_profile(profile, env):
    lock = checked(ROOT / (profile + '.lock'))
    done = checked(ROOT / (profile + '.done'))
    deadline = time.monotonic() + 600
    while True:
        if done.exists():
            return
        try:
            lock.mkdir()
            break
        except FileExistsError:
            if time.monotonic() >= deadline:
                raise SystemExit('Build profile lock timed out')
            time.sleep(2)
    try:
        if not done.exists():
            build_kernel(profile, env)
            done.write_text('PASS\n', encoding='utf-8')
    finally:
        lock.rmdir()


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('profile', choices=('ordinary', 'qualification', 'loader', 'all'))
    args = parser.parse_args()
    checked(ROOT, tree=True)
    env = build_environment()
    if args.profile in ('ordinary', 'all'):
        build_profile('ordinary', env)
    if args.profile in ('qualification', 'all'):
        build_profile('qualification', env)
    if args.profile in ('loader', 'all'):
        build_loader(env)
    (checked(ROOT / 'evidence' / 'build-configuration.json')).write_text(json.dumps({
        'source_head': subprocess.check_output(['git', 'rev-parse', 'HEAD'], cwd=REPO, text=True).strip(),
        'qualification_flags': FLAGS.split(), 'ordinary_extra_flags': [],
        'architecture': 'amd64', 'output_root': str(ROOT),
    }, indent=2) + '\n', encoding='utf-8')


if __name__ == '__main__':
    main()
