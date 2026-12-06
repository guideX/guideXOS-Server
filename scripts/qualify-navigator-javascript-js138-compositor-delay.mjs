import { spawnSync } from 'node:child_process';
import { createHash } from 'node:crypto';
import { existsSync, mkdirSync, readFileSync, writeFileSync } from 'node:fs';
import path from 'node:path';
import { fileURLToPath } from 'node:url';

const root = path.resolve(path.dirname(fileURLToPath(import.meta.url)), '..');
const evidence = path.resolve(process.argv[2] ?? '');
const compiler = 'C:\\mingw64\\bin\\x86_64-w64-mingw32-g++.exe';
const source = 'tests/navigator_javascript_js138_compositor_delay_test.cpp';

function run(label, executable, args, timeout = 120_000) {
  const result = spawnSync(executable, args, {
    cwd: root,
    encoding: 'utf8',
    timeout,
    maxBuffer: 8 * 1024 * 1024,
    windowsHide: true,
  });
  const stdout = result.stdout ?? '';
  const stderr = result.stderr ?? '';
  const exitCode = result.status ?? (result.error ? 124 : 1);
  writeFileSync(path.join(evidence, `${label}.stdout.log`), stdout);
  writeFileSync(path.join(evidence, `${label}.stderr.log`), stderr);
  writeFileSync(path.join(evidence, `${label}.exit-code.txt`), `${exitCode}\n`);
  if (result.error || exitCode !== 0)
    throw new Error(`${label} failed (exit ${exitCode}): ${result.error?.message ?? stderr}`);
  return stdout;
}

function main() {
  if (!process.argv[2]) throw new Error('Pass a new external evidence directory.');
  if (existsSync(evidence)) throw new Error(`Refusing to overwrite evidence: ${evidence}`);
  if (!existsSync(compiler)) throw new Error(`Compiler not found: ${compiler}`);
  mkdirSync(evidence, { recursive: true });
  const version = run('compiler-version', compiler, ['-dumpfullversion']).trim();
  const target = run('compiler-target', compiler, ['-dumpmachine']).trim();
  if (version !== '15.2.0' || target !== 'x86_64-w64-mingw32')
    throw new Error(`Unexpected compiler profile: ${version}/${target}`);
  const executable = path.join(evidence, 'compositor-delay.exe');
  run('compile', compiler, [
    '-std=c++17', '-O2', '-Wall', '-Wextra', '-Werror', '-pedantic',
    '-pthread', '-iquote', '.', source, '-o', executable,
  ]);
  const output = run('delayed-worker-test', executable, []);
  const matches = output.match(/^PASS:/gm) ?? [];
  if (matches.length !== 7 || !output.includes('checks: 7/7 passed'))
    throw new Error(`Unexpected compositor test output (${matches.length}/7 checks).`);
  const bytes = readFileSync(executable);
  writeFileSync(path.join(evidence, 'qualification.json'), `${JSON.stringify({
    status: 'Passed',
    compiler,
    compilerVersion: version,
    target,
    source,
    checks: 7,
    delayedWorkerBarrier: true,
    retriesStopRequestAfterTimeout: true,
    teardownWaitsForConfirmedCompletion: true,
    testProcessExit: 0,
    executableBytes: bytes.length,
    executableSha256: createHash('sha256').update(bytes).digest('hex'),
    guestExecution: false,
  }, null, 2)}\n`);
  process.stdout.write('JS138 compositor delayed-worker qualification PASS\n');
  process.stdout.write(`${output}`);
}

try { main(); }
catch (error) { process.stderr.write(`${error.stack ?? error}\n`); process.exitCode = 1; }
