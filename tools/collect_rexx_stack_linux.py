#!/usr/bin/env python3
"""Collect a Linux GCC / Microsoft ABI comparison, not a MinGW kernel build."""
import argparse
import hashlib
import json
import pathlib
import shlex
import subprocess
import tempfile

SOURCES = (
    ['rexx_' + n + '.c' for n in
     ('lexer', 'parser', 'compiler', 'data_stack', 'vm', 'builtin',
      'numeric', 'output', 'os_io', 'cli')] +
    ['kernel/shell/rexx_' + n + '.cpp' for n in
     ('shell_cmd', 'vfs_bridge', 'alloc', 'invocation_gate', 'private_stack')] +
    ['kernel/core/' + n + '.cpp' for n in
     ('guarded_supervisor_stack', 'cxx_runtime', 'interrupts',
      'native_elf_baremetal', 'protected_task')]
)

def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()

def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('--output', required=True, type=pathlib.Path)
    p.add_argument('--cc', default='gcc')
    p.add_argument('--cxx', default='g++')
    args = p.parse_args()
    root = pathlib.Path(__file__).resolve().parents[1]
    output = args.output.resolve()
    output.mkdir(parents=True, exist_ok=False)
    common = [
        '-O2', '-ffreestanding', '-fno-builtin', '-nostdlib',
        '-fno-pic', '-fno-pie', '-fno-stack-check', '-fno-stack-protector',
        '-m64', '-mabi=ms', '-mcmodel=large', '-mno-red-zone',
        '-mno-mmx', '-mno-sse', '-mno-sse2', '-fstack-usage', '-fcallgraph-info=su',
        '-DGXOS_BARE_METAL', '-DGXOS_REXX_INTEGRATION',
        '-DGXOS_REXX_RECOVERY7_GUARDED_STACK',
        '-I.', '-Ikernel', '-Ikernel/core/include', '-Ikernel/arch/amd64/include'
    ]
    alloc = ['-D' + n + '=guidexos_rexx_' + n for n in ('malloc', 'calloc', 'realloc', 'free')]
    commands, deps = [], {}
    reports = output / 'reports'
    reports.mkdir()
    with tempfile.TemporaryDirectory() as tmp:
        tmp = pathlib.Path(tmp)
        for source in SOURCES:
            c = source.endswith('.c')
            compiler = args.cc if c else args.cxx
            flags = (['-x', 'c', '-std=c11', '-fstack-clash-protection'] + alloc
                     if c else ['-std=c++14', '-fno-exceptions', '-fno-rtti', '-nostdinc++'])
            # Only REXX C and bridge units receive stack-clash protection in
            # the production Makefile. The selected core runtime units do not.
            if source.startswith('kernel/shell/') or source == 'kernel/core/guarded_supervisor_stack.cpp':
                flags.append('-fstack-clash-protection')
            stem = pathlib.Path(source).stem
            obj, dep = tmp / (stem + '.o'), tmp / (stem + '.d')
            cmd = [compiler, *common, *flags, '-MMD', '-MF', str(dep), '-c', source, '-o', str(obj)]
            subprocess.run(cmd, cwd=root, check=True)
            commands.append([v.replace(str(tmp), '<temporary>') for v in cmd])
            # Make depfiles escape spaces and wrap lines.
            content = dep.read_text().replace('\\\n', ' ')
            for name in shlex.split(content.split(':', 1)[1]):
                path = (root / name).resolve()
                if path.is_relative_to(root):
                    deps[str(path.relative_to(root))] = digest(path)
            for suffix in ('.ci', '.su'):
                src = tmp / (stem + suffix)
                (reports / src.name).write_bytes(src.read_bytes())
    versions = {c: subprocess.check_output([c, '--version'], text=True).splitlines()[0]
                for c in (args.cc, args.cxx)}
    targets = {c: subprocess.check_output([c, '-dumpmachine'], text=True).strip()
               for c in (args.cc, args.cxx)}
    manifest = {'profile': 'LINUX_ELF_MS_ABI_COMPARISON_NOT_PRODUCTION_MINGW',
                'versions': versions, 'targets': targets, 'commands': commands,
                'source_dependencies_sha256': dict(sorted(deps.items())),
                'reports_sha256': {p.name: digest(p) for p in sorted(reports.iterdir())}}
    (output / 'manifest.json').write_text(json.dumps(manifest, indent=2, sort_keys=True) + '\n')

if __name__ == '__main__':
    main()
