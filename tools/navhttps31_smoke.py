"""Run existing controlled E scenarios with isolated outputs and no port eviction."""
import argparse
import os
import subprocess
import sys
import uuid

from build_output_guard import REPO, check_output
from navhttps30_guest import qac_path

ROOT = REPO / 'out/navhttps31-guest-qualification'
SOURCE = REPO / 'scripts/smoke-navigator-kernel.ps1'
LOADER = REPO / 'out/navhttps30-guest-qualification/package/ESP/EFI/BOOT/BOOTX64.EFI'


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('scenario', choices=('g5', 'https'))
    args = parser.parse_args()
    check_output(ROOT, ROOT.parent, tree=True)
    folder = check_output(ROOT / ('smoke-' + uuid.uuid4().hex), ROOT)
    folder.mkdir(parents=True)
    script = SOURCE.read_text(encoding='utf-8-sig')
    original = '$Root = Split-Path -Parent (Split-Path -Parent $MyInvocation.MyCommand.Path)'
    if script.count(original) != 1:
        raise RuntimeError('Smoke root assignment changed')
    script = script.replace(original, "$Root = '" + str(REPO).replace("'", "''") + "'")
    # Relative, short object paths keep the Windows linker command below its
    # command-line limit. Each attempt gets a fresh guarded build tree.
    build = check_output(REPO / 'out' / ('navhttps31-build-' + uuid.uuid4().hex[:8]), REPO / 'out')
    build.mkdir()
    build_dir = '$kernelBuildOutput = Join-Path $artifactRoot \'kernel-build\''
    make_dir = "$kernelBuildOutputForMake = $kernelBuildOutput.Replace('\\', '/')"
    built_image = "$builtKernel = Join-Path $artifactRoot 'kernel-build\\bin\\kernel.elf'"
    if any(script.count(part) != 1 for part in (build_dir, make_dir, built_image)):
        raise RuntimeError('Smoke build paths changed')
    script = script.replace(build_dir, "$kernelBuildOutput = Join-Path $Root '" +
                            build.relative_to(REPO).as_posix() + "'")
    script = script.replace(make_dir, "$kernelBuildOutputForMake = '../out/" + build.name + "'")
    script = script.replace(built_image, "$builtKernel = Join-Path $kernelBuildOutput 'bin\\kernel.elf'")
    start = script.index('function Clear-NavigatorKernelSmokePortConflicts {')
    end = script.index('function Get-NavigatorKernelSmokeUdpPortOwners', start)
    script = script[:start] + '''function Clear-NavigatorKernelSmokePortConflicts {
    param([int[]]$Ports)
    $owners = @(Get-NavigatorKernelSmokePortOwners -Ports $Ports)
    if ($owners.Count -gt 0) { throw "Fixture ports are occupied. No process was stopped." }
}

''' + script[end:]
    launch = '$qacRun = Start-NavigatorQacManagedQemu'
    if script.count(launch) != 1:
        raise RuntimeError('Smoke QAC launch changed')
    script = script.replace(launch, '''$qacList = (& $script:qacCliPath list 2>&1 | Out-String)
            if ($LASTEXITCODE -ne 0 -or $qacList -notmatch 'Reservations: 0' -or
                $qacList -match 'Recovery: Required|Coordinator warning:') {
                throw "QAC is occupied or requires recovery. No guest requested. $qacList"
            }
            ''' + launch)
    generated = folder / 'smoke.ps1'
    generated.write_text(script, encoding='utf-8-sig')
    qac = qac_path()
    listing = subprocess.run([str(qac), 'list'], capture_output=True, text=True, timeout=20)
    (folder / 'qac-before-build.txt').write_text(listing.stdout + listing.stderr, encoding='utf-8')
    if listing.returncode or 'Coordinator: Online' not in listing.stdout or 'Reservations: 0' not in listing.stdout:
        print('NAVHTTPS31_SMOKE=BLOCKED', folder, flush=True)
        return 2
    env = {k: v for k, v in os.environ.items() if not k.upper().startswith(('GXOS_', 'MAKE', 'GNUMAKE', 'MFLAGS', 'GCC_', 'CL_'))
           and k.upper() != 'PSMODULEPATH'
           and k.upper() not in ('CFLAGS', 'CXXFLAGS', 'CPPFLAGS', 'LDFLAGS', 'CL', '_CL_', 'LINK', '_LINK_', 'LIBPATH', 'INCLUDE')}
    temp = folder / 'tmp'
    temp.mkdir()
    env.update(TEMP=str(temp), TMP=str(temp), PYTHONDONTWRITEBYTECODE='1', GUIDEXOS_QAC_CLI=str(qac))
    command = ['powershell', '-NoProfile', '-ExecutionPolicy', 'Bypass', '-File', str(generated),
               '-ArtifactPath', str(folder / 'artifacts'), '-BootloaderPath', str(LOADER), '-TimeoutSeconds', '180']
    if args.scenario == 'g5':
        command += ['-ScenarioFilter', 'navhttps24_g5_candidate_qualification', '-CandidateBundlePath',
                    str(REPO / 'assets/certs/candidates/digicert-tls-ecc-p384-root-g5-navhttps23.pem'),
                    '-CandidateRotationId', 'navhttps24-digicert-g5']
    else:
        command += ['-Navhttps17Qualification', '-ScenarioFilter', 'production_validated']
    print('Evidence:', folder, flush=True)
    with (folder / 'smoke.log').open('wb') as log:
        result = subprocess.run(command, cwd=REPO, env=env, stdout=log, stderr=subprocess.STDOUT, timeout=900)
    after = subprocess.run([str(qac), 'list'], capture_output=True, text=True, timeout=20)
    (folder / 'qac-after.txt').write_text(after.stdout + after.stderr, encoding='utf-8')
    print('NAVHTTPS31_SMOKE_EXIT=', result.returncode, flush=True)
    return result.returncode


if __name__ == '__main__':
    try:
        raise SystemExit(main())
    except (OSError, RuntimeError, ValueError, subprocess.SubprocessError) as exc:
        print('NAVHTTPS31_SMOKE=FAIL', exc, file=sys.stderr)
        raise SystemExit(1)
