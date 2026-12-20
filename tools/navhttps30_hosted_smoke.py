"""Run hosted Navigator smoke with all network requests restricted to loopback."""
import os
from pathlib import Path
import shutil
import socket
import subprocess
import sys
import time

from navhttps30_build import build_environment
from navhttps30_paths import REPO, ROOT, checked


def main():
    reuse = sys.argv[1:] == ['--reuse-build']
    if sys.argv[1:] and not reuse:
        raise SystemExit('Usage: navhttps30_hosted_smoke.py [--reuse-build]')
    base = checked(ROOT / 'build/hosted-smoke', tree=True)
    if base.exists() and not reuse:
        raise SystemExit('Hosted smoke output already exists; preserve it before rerunning')
    if reuse and not (base / 'navigator-hosted.exe').is_file():
        raise SystemExit('Hosted smoke executable is missing')
    base.mkdir(parents=True, exist_ok=True)
    runtime = checked(ROOT / ('tmp/hosted-smoke-runtime-recheck' if reuse else 'tmp/hosted-smoke-runtime'))
    runtime.mkdir(parents=True, exist_ok=False)
    env = build_environment()
    # The standard hosted smoke includes two live example.com checks. Omit those
    # in this isolated test copy and enforce a loopback-only request boundary.
    server = (REPO / 'server.cpp').read_bytes()
    start = b'    const std::string trustedHttpsUrl = "https://example.com/";'
    end = b'    const std::string httpsBasicUrl = '
    if server.count(start) != 1 or server.count(end) != 1:
        raise SystemExit('Hosted smoke source markers changed')
    first, last = server.index(start), server.index(end)
    if first >= last:
        raise SystemExit('Invalid hosted smoke source markers')
    (base / 'server.cpp').write_bytes(server[:first] + server[last:])
    web = (REPO / 'guide_web_http.cpp').read_bytes()
    marker = b'\tParsedHttpUrl parsed = parseHttpUrl(url);'
    # Restrict the actual request path, including redirects.
    start_index = web.index(b'static HttpResponse sendSingleHttpRequest(')
    index = web.index(marker, start_index) + len(marker)
    guard = (b'\n\tif (parsed.host != "localhost" && parsed.host != "127.0.0.1") {\n'
             b'\t\tsetError(response, HttpError::ResolveFailed, "Hosted smoke permits loopback only.");\n'
             b'\t\treturn response;\n\t}\n')
    (base / 'guide_web_http.cpp').write_bytes(web[:index] + guard + web[index:])
    batch = (REPO / 'build.bat').read_text(encoding='utf-8')
    sources = batch.split('set SOURCES=^', 1)[1].split('REM Output', 1)[0].replace('^', ' ').split()
    sources = [str(base / s) if s in ('server.cpp', 'guide_web_http.cpp') else str(REPO / s) for s in sources]
    compiler = shutil.which('g++') or 'C:/mingw64/bin/g++.exe'
    includes = ['third_party/mbedtls/include', 'third_party/mbedtls/tf-psa-crypto/include',
                'third_party/mbedtls/tf-psa-crypto/drivers/builtin/include',
                'third_party/mbedtls/tf-psa-crypto/drivers/builtin/src',
                'third_party/mbedtls/tf-psa-crypto/dispatch', 'third_party/mbedtls/tf-psa-crypto/extras',
                'third_party/mbedtls/tf-psa-crypto/platform', 'third_party/mbedtls/tf-psa-crypto/utilities']
    exe = base / 'navigator-hosted.exe'
    command = [compiler, '-std=c++17', '-Wall', '-O2', '-iquote', str(REPO),
               *['-I' + str(REPO / p) for p in includes],
               '-DMBEDTLS_CONFIG_FILE="guidexos/mbedtls_config.h"',
               '-DTF_PSA_CRYPTO_CONFIG_FILE="guidexos/crypto_config.h"', *sources,
               '-lws2_32', '-lsecur32', '-lcrypt32', '-lbcrypt', '-lgdi32', '-luser32', '-lmsimg32',
               '-o', str(exe)]
    if not reuse:
        print('Compiling isolated loopback-only hosted smoke', flush=True)
        with (base / 'compile.log').open('wb') as log:
            subprocess.run(command, cwd=REPO, env=env, stdout=log, stderr=subprocess.STDOUT,
                           check=True, timeout=600)
    for folder in ('docs', 'navigator-smoke'):
        shutil.copytree(REPO / folder, runtime / folder)
    for folder in ('Fonts', 'Images', 'Backgrounds'):
        shutil.copytree(REPO / 'assets' / folder, runtime / 'assets' / folder)
    subprocess.run([sys.executable, '-B', str(REPO / 'scripts/generate-navigator-persistent-fixtures.py'),
                    '--output-dir', str(runtime / 'navigator-smoke/generated')], env=env, check=True, timeout=60)
    for port in (8080, 8443):
        with socket.socket() as s:
            s.bind(('127.0.0.1', port))
    http = str(REPO / 'scripts/navigator_kernel_http_server.py')
    common = [sys.executable, '-B', http, '--host', '127.0.0.1', '--root', str(runtime)]
    cert = REPO / 'scripts/fixtures/navigator-smoke-localhost.crt'
    key = REPO / 'scripts/fixtures/navigator-smoke-localhost.key'
    commands = [common + ['--port', '8080', '--https-port', '8443'],
                common + ['--port', '8443', '--http-port', '8080', '--tls-cert', str(cert), '--tls-key', str(key)]]
    processes = []
    suffix = '-recheck' if reuse else ''
    try:
        for i, command in enumerate(commands):
            with (base / f'server-{i}{suffix}.log').open('wb') as log:
                processes.append(subprocess.Popen(command, cwd=runtime, env=env, stdout=log,
                                                  stderr=subprocess.STDOUT, creationflags=subprocess.CREATE_NO_WINDOW))
        time.sleep(1)
        if any(p.poll() is not None for p in processes):
            raise RuntimeError('Loopback fixture server exited early')
        env.update(GXOS_NAVIGATOR_SMOKE_ALLOW_SELF_SIGNED_LOCALHOST='1',
                   GXOS_NAVIGATOR_SMOKE_EXPECT_SMOKE_LOCALHOST_BYPASS='1', GXOS_NAVIGATOR_SMOKE_DEFER_PAINT='1')
        with (base / f'smoke{suffix}.log').open('wb') as log, (base / f'smoke{suffix}.stderr.log').open('wb') as err:
            subprocess.run([str(exe)], cwd=runtime, env=env, input=b'navigator.smoke\nexit\n',
                           stdout=log, stderr=err, timeout=300, check=True,
                           creationflags=subprocess.CREATE_NO_WINDOW)
        output = (base / f'smoke{suffix}.log').read_text(encoding='utf-8', errors='replace')
        if 'NAVIGATOR_SMOKE_RESULT: PASS' not in output:
            raise RuntimeError('Hosted smoke failed; inspect smoke.log')
        print('NAVHTTPS30_HOSTED_SMOKE=PASS (two public-origin checks omitted)', flush=True)
    finally:
        for p in processes:
            if p.poll() is None:
                p.terminate()
                p.wait(timeout=10)


if __name__ == '__main__':
    main()
