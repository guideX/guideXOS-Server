import { createHash } from 'node:crypto';
import { execFileSync, spawnSync } from 'node:child_process';
import { existsSync, mkdirSync, readFileSync, readdirSync, writeFileSync } from 'node:fs';
import path from 'node:path';
import { fileURLToPath } from 'node:url';

const root = path.resolve(path.dirname(fileURLToPath(import.meta.url)), '..');
const evidence = path.resolve(process.argv[2] ?? '');
const start = Number(process.argv[3] ?? 0);
const count = Number(process.argv[4] ?? 123);
const timeoutMs = 600_000;
const powerShell = 'pwsh.exe';

function lanes(files) {
  return files.filter((name) =>
    /^smoke-navigator-javascript-(?:lexer|parser|runtime|portable-execution|js\d+r?\d*)\.ps1$/i.test(name))
    .sort((left, right) => {
      const version = (name) => {
        const match = name.match(/js(\d+r?\d*)/i);
        return match ? Number.parseInt(match[1], 10) : 0;
      };
      return version(left) - version(right) || left.localeCompare(right);
    });
}

function parameterBlock(source) {
  return source.match(/^param\s*\(([\s\S]*?)\)/i)?.[1] ?? '';
}

function outputArgument(parameters, laneDirectory) {
  for (const name of ['LogDirectory', 'OutputDirectory', 'EvidenceDirectory']) {
    if (new RegExp(`\\$${name}\\b`, 'i').test(parameters))
      return [`-${name}`, path.join(laneDirectory, 'script-output')];
  }
  return [];
}

function main() {
  if (!process.argv[2]) throw new Error('Pass a new external evidence directory.');
  if (!Number.isInteger(start) || start < 0 || !Number.isInteger(count) || count < 1)
    throw new Error('Batch start must be nonnegative and count must be positive.');
  if (existsSync(evidence)) throw new Error(`Refusing to overwrite evidence: ${evidence}`);
  const shellPath = execFileSync(powerShell,
    ['-NoLogo', '-NoProfile', '-NonInteractive', '-Command',
      '(Get-Command pwsh.exe).Source'],
    { cwd: root, encoding: 'utf8', windowsHide: true }).trim();
  mkdirSync(evidence, { recursive: true });
  const scripts = lanes(readdirSync(path.join(root, 'scripts')));
  const subset = scripts.slice(start, start + count);
  const results = [];

  for (let offset = 0; offset < subset.length; offset += 1) {
    const script = subset[offset];
    const index = start + offset;
    const lane = `${String(index + 1).padStart(3, '0')}-${script.replace(/^smoke-navigator-javascript-/i, '').replace(/\.ps1$/i, '')}`;
    const laneDirectory = path.join(evidence, lane);
    const tempDirectory = path.join(laneDirectory, 'temp');
    mkdirSync(tempDirectory, { recursive: true });
    const source = readFileSync(path.join(root, 'scripts', script), 'utf8');
    const args = [
      '-NoLogo', '-NoProfile', '-NonInteractive', '-ExecutionPolicy', 'Bypass',
      '-File', path.join(root, 'scripts', script),
      ...outputArgument(parameterBlock(source), laneDirectory),
    ];
    const result = spawnSync(powerShell, args, {
      cwd: root,
      encoding: 'utf8',
      timeout: timeoutMs,
      maxBuffer: 64 * 1024 * 1024,
      windowsHide: true,
      env: { ...process.env, TEMP: tempDirectory, TMP: tempDirectory },
    });
    const stdout = result.stdout ?? '';
    const stderr = result.stderr ?? '';
    const exitCode = result.status ?? (result.error?.code === 'ETIMEDOUT' ? 124 : 1);
    writeFileSync(path.join(laneDirectory, 'runner.stdout.log'), stdout);
    writeFileSync(path.join(laneDirectory, 'runner.stderr.log'), stderr);
    const record = {
      index: index + 1,
      script,
      scriptSha256: createHash('sha256').update(source).digest('hex'),
      command: [shellPath, ...args],
      workingDirectory: root,
      timeoutMs,
      processExitCode: exitCode,
      timedOut: Boolean(result.error?.code === 'ETIMEDOUT'),
      signal: result.signal ?? null,
      status: exitCode === 0 ? 'PASS' : 'FAIL_OR_UNQUALIFIED',
      supplementalChecksExecuted: true,
    };
    writeFileSync(path.join(laneDirectory, 'result.json'),
      `${JSON.stringify(record, null, 2)}\n`);
    results.push(record);
    process.stdout.write(`${String(index + 1).padStart(3, '0')}/${scripts.length} ${record.status} ${script} exit=${exitCode}${record.timedOut ? ' timeout' : ''}\n`);
  }

  const summary = {
    runner: shellPath,
    start: start + 1,
    end: start + subset.length,
    total: subset.length,
    timeoutPerScriptMs: timeoutMs,
    passed: results.filter((item) => item.status === 'PASS').length,
    failedOrUnqualified: results.filter((item) => item.status !== 'PASS').length,
    supplementalPowerShellChecks: 'Executed in each complete smoke script, including strict syntax builds and source-specific checks where defined.',
    results,
  };
  writeFileSync(path.join(evidence,
    `powershell-batch-${String(start + 1).padStart(3, '0')}.json`),
    `${JSON.stringify(summary, null, 2)}\n`);
  process.stdout.write(`${JSON.stringify({
    start: summary.start,
    end: summary.end,
    total: summary.total,
    passed: summary.passed,
    failedOrUnqualified: summary.failedOrUnqualified,
    failures: results.filter((item) => item.status !== 'PASS'),
  })}\n`);
}

main();
