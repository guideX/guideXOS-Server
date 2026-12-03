import fs from 'node:fs/promises';
import path from 'node:path';
import crypto from 'node:crypto';
import { execFile } from 'node:child_process';
import { promisify } from 'node:util';
import { fileURLToPath } from 'node:url';

const run = promisify(execFile);
const root = path.resolve(path.dirname(fileURLToPath(import.meta.url)), '..');
const evidence = path.resolve(process.argv[2] ?? '');

function arrayValue(source, name) {
  const regex = new RegExp(`\\$${name}\\s*=\\s*(?:\\$([A-Za-z_]\\w*)\\s*\\+\\s*)?@\\(([\\s\\S]*?)\\)`, 'i');
  const match = source.match(regex);
  if (!match) return null;
  let values = [...match[2].matchAll(/["']([^"']+)["']/g)].map((item) => item[1]);
  if (match[1]) {
    const base = arrayValue(source, match[1]);
    if (base) values = [...base, ...values];
  }
  return values;
}

function scalarValue(source, name) {
  const match = source.match(new RegExp(`\\$${name}\\s*=\\s*["']([^"']+)["']`, 'i'));
  return match?.[1] ?? null;
}

function commandBlocks(source) {
  const lines = source.split(/\r?\n/);
  const result = [];
  const continuation = String.fromCharCode(96);
  for (let index = 0; index < lines.length; index += 1) {
    if (!/^\s*\$[A-Za-z_]\w*\s*=\s*&\s*(?:g\+\+|\$Compiler|\$compiler)\s+/i.test(lines[index])) continue;
    let block = lines[index];
    while (block.trimEnd().endsWith(continuation) && index + 1 < lines.length) {
      block = `${block.trimEnd().slice(0, -1)} ${lines[++index].trim()}`;
    }
    result.push(block);
  }
  return result;
}

function words(source) {
  return [...source.matchAll(/"(?:[^"\\]|\\.)*"|'[^']*'|[^\s]+/g)]
    .map((match) => match[0].replace(/^["']|["']$/g, ''));
}

function makeArgs(source, block, executable) {
  const scalarTest = scalarValue(source, 'testSource') || scalarValue(source, 'TestSource');
  const arrays = {};
  for (const name of [
    'baseFlags', 'linkFlags', 'qualificationFlags', 'diagnosticFlags',
    'defines', 'flags', 'stackCompileFlags', 'lifetimeDiagnosticFlags',
    'sources', 'testSource',
  ]) arrays[name.toLowerCase()] = arrayValue(source, name) ?? [];
  if (scalarTest) arrays.testsource = [scalarTest];
  const raw = block.replace(/^\s*\$[A-Za-z_]\w*\s*=\s*&\s*(?:g\+\+|\$Compiler|\$compiler)\s+/i, '');
  const args = [];
  for (const token of words(raw)) {
    if (token === '2>&1') break;
    const key = token.replace(/^[@$]/, '').toLowerCase();
    if (token.startsWith('@')) {
      if (arrays[key]) args.push(...arrays[key]);
      else args.push(token);
    } else if (token.startsWith('$')) {
      if (key === 'exe') args.push(executable);
      else if (arrays[key]) args.push(...arrays[key]);
      else args.push(token);
    } else args.push(token);
  }
  return args;
}

function lanes(files) {
  return files.filter((name) => /^smoke-navigator-javascript-(?:lexer|parser|runtime|portable-execution|js\d+r?\d*)\.ps1$/i.test(name))
    .sort((left, right) => {
      const version = (name) => {
        const match = name.match(/js(\d+r?\d*)/i);
        return match ? Number.parseInt(match[1], 10) : 0;
      };
      return version(left) - version(right) || left.localeCompare(right);
    });
}

async function execute(binary, args, cwd) {
  try {
    const result = await run(binary, args, {
      cwd,
      windowsHide: true,
      timeout: 180_000,
      maxBuffer: 8 * 1024 * 1024,
    });
    return { code: 0, stdout: result.stdout ?? '', stderr: result.stderr ?? '' };
  } catch (error) {
    return {
      code: typeof error.code === 'number' ? error.code : error.killed ? 124 : 1,
      stdout: error.stdout ?? '',
      stderr: error.stderr ?? String(error),
    };
  }
}

async function main() {
  if (!process.argv[2]) throw new Error('Pass an external evidence directory.');
  const start = Number(process.argv[3] ?? 0);
  const count = Number(process.argv[4] ?? 31);
  if (!Number.isInteger(start) || start < 0 || !Number.isInteger(count) || count < 1) {
    throw new Error('Batch start must be nonnegative and count must be positive.');
  }
  await fs.mkdir(evidence, { recursive: true });
  const scripts = lanes(await fs.readdir(path.join(root, 'scripts')));
  const subset = scripts.slice(start, start + count);
  const results = [];
  for (let offset = 0; offset < subset.length; offset += 1) {
    const script = subset[offset];
    const globalIndex = start + offset;
    const source = await fs.readFile(path.join(root, 'scripts', script), 'utf8');
    const blocks = commandBlocks(source);
    const block = blocks.find((line) => /-o\s+\$exe\b/i.test(line) || /-o\s+\$Exe\b/i.test(line))
      ?? blocks.find((line) => /\.cpp/.test(line) && !/-fsyntax-only/.test(line) && !/\s-c\s/.test(line));
    const lane = `${String(globalIndex + 1).padStart(3, '0')}-${script.replace(/^smoke-navigator-javascript-/i, '').replace(/\.ps1$/i, '')}`;
    const laneDirectory = path.join(evidence, lane);
    await fs.mkdir(laneDirectory, { recursive: true });
    let args = makeArgs(source, block ?? '', path.join(laneDirectory, 'matrix-output.exe'));
    const testSource = scalarValue(source, 'testSource')
      ?? scalarValue(source, 'TestSource')
      ?? args.find((value) => /^tests\/.*\.cpp$/i.test(value))
      ?? '';
    const expectedExecutable = path.join(laneDirectory,
      path.basename(testSource || 'matrix-output.cpp').replace(/\.cpp$/i, '.exe'));
    args = args.map((value) => value.endsWith('matrix-output.exe') ? expectedExecutable : value);
    const unresolved = args.filter((value) => /^[$@]/.test(value));
    const command = {
      script,
      scriptSha256: crypto.createHash('sha256').update(source).digest('hex'),
      testSource,
      args,
      workingDirectory: root,
      runner: 'Node direct translation of the primary g++ command; supplemental PowerShell-only checks are not counted',
    };
    await fs.writeFile(path.join(laneDirectory, 'command.json'), JSON.stringify(command, null, 2));
    let build = {
      code: 125,
      stdout: '',
      stderr: !block ? 'No primary compiler command found'
        : unresolved.length ? `Unresolved PowerShell tokens: ${unresolved.join(', ')}` : '',
    };
    let test = { code: null, stdout: '', stderr: '' };
    if (block && testSource && !unresolved.length && args.includes(testSource) && args.includes('-o')) {
      build = await execute('g++', args, root);
      await fs.writeFile(path.join(laneDirectory, 'build.stdout.log'), build.stdout);
      await fs.writeFile(path.join(laneDirectory, 'build.stderr.log'), build.stderr);
      if (build.code === 0) {
        test = await execute(expectedExecutable, [], root);
        await fs.writeFile(path.join(laneDirectory, 'test.stdout.log'), test.stdout);
        await fs.writeFile(path.join(laneDirectory, 'test.stderr.log'), test.stderr);
      }
    }
    const combined = `${test.stdout}\n${test.stderr}`;
    const result = {
      index: globalIndex + 1,
      script,
      testSource,
      buildExitCode: build.code,
      testExitCode: test.code,
      status: build.code === 0 && test.code === 0 ? 'PASS' : 'FAIL_OR_UNQUALIFIED',
      reportedAssertions: combined.match(/\d+\s*\/\s*\d+\s*(?:assertions?|checks?)/ig) ?? [],
    };
    await fs.writeFile(path.join(laneDirectory, 'result.json'), JSON.stringify(result, null, 2));
    results.push(result);
    process.stdout.write(`${String(globalIndex + 1).padStart(3, '0')}/${scripts.length} ${result.status} ${script}\n`);
  }
  const summary = {
    start: start + 1,
    end: start + subset.length,
    total: subset.length,
    passed: results.filter((item) => item.status === 'PASS').length,
    failedOrUnqualified: results.filter((item) => item.status !== 'PASS').length,
    results,
  };
  await fs.writeFile(path.join(evidence, `batch-${String(start + 1).padStart(3, '0')}.json`),
    `${JSON.stringify(summary, null, 2)}\n`);
  process.stdout.write(`${JSON.stringify({
    start: summary.start, end: summary.end, total: summary.total,
    passed: summary.passed, failedOrUnqualified: summary.failedOrUnqualified,
    failures: results.filter((item) => item.status !== 'PASS'),
  })}\n`);
}

main().catch((error) => {
  process.stderr.write(`${error.stack ?? error}\n`);
  process.exitCode = 1;
});
