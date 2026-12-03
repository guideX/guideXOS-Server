import { spawnSync } from 'node:child_process';
import { existsSync, mkdirSync, writeFileSync } from 'node:fs';
import path from 'node:path';
import { fileURLToPath } from 'node:url';

const root = path.resolve(path.dirname(fileURLToPath(import.meta.url)), '..');
const evidence = path.resolve(process.argv[2] ?? '');
const compiler = 'C:\\mingw64\\bin\\x86_64-w64-mingw32-g++.exe';
const commonFlags = ['-std=c++17', '-O2', '-Wall', '-Wextra', '-Werror',
  '-pedantic', '-iquote', '.', '-iquote', 'tests'];
const coreSources = [
  'navigator_javascript/value.cpp',
  'navigator_javascript/environment.cpp',
  'navigator_javascript/object_storage.cpp',
  'navigator_javascript/ast.cpp',
  'navigator_javascript/lexer.cpp',
  'navigator_javascript/parser.cpp',
];
const cases = [
  {
    name: 'shared-reviver',
    sources: ['tests/navigator_javascript_js133_shared_reviver_test.cpp',
      'navigator_javascript/value.cpp',
      'navigator_javascript/object_storage.cpp'],
    expected: 'Navigator JavaScript JS133 shared reviver checks: 116/116 passed',
  },
  {
    name: 'callable-reviver',
    sources: ['tests/navigator_javascript_js133_callable_reviver_test.cpp',
      'tests/navigator_javascript_js131_resource_readiness_anchor.cpp',
      'tests/navigator_javascript_js132_freestanding_run_anchor.cpp',
      'tests/navigator_javascript_js133_shared_reviver_anchor.cpp',
      ...coreSources],
    expected: 'Navigator JavaScript JS133 callable reviver checks: 24/24 passed',
  },
  {
    name: 'resource-closure',
    sources: ['tests/navigator_javascript_js132_resource_closure_test.cpp',
      'tests/navigator_javascript_js131_resource_readiness_anchor.cpp',
      'tests/navigator_javascript_js132_freestanding_run_anchor.cpp',
      ...coreSources],
    expected: 'Navigator JavaScript JS132 resource closure checks: 27/27 passed',
  },
];

function run(label, executable, args, cwd) {
  const result = spawnSync(executable, args, {
    cwd, encoding: 'utf8', timeout: 300_000, maxBuffer: 16 * 1024 * 1024,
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
  const version = run('compiler-version', compiler, ['-dumpfullversion'], root).trim();
  const target = run('compiler-target', compiler, ['-dumpmachine'], root).trim();
  if (version !== '15.2.0' || target !== 'x86_64-w64-mingw32')
    throw new Error(`Unexpected compiler profile: GCC ${version}, ${target}`);

  const results = [];
  for (const test of cases) {
    const executable = path.join(evidence, `${test.name}.exe`);
    const compileArgs = [...commonFlags, ...test.sources, '-o', executable];
    writeFileSync(path.join(evidence, `${test.name}.compile-command.json`),
      `${JSON.stringify({ executable: compiler, args: compileArgs }, null, 2)}\n`);
    run(`${test.name}-compile`, compiler, compileArgs, root);
    const output = run(`${test.name}-run`, executable, [], root);
    if (!output.includes(test.expected))
      throw new Error(`${test.name} output missed the expected PASS line.`);
    results.push({ name: test.name, expected: test.expected, processExit: 0 });
  }
  writeFileSync(path.join(evidence, 'qualification.json'),
    `${JSON.stringify({ status: 'Passed', compiler, version, target,
      language: 'C++17', flags: commonFlags, results }, null, 2)}\n`);
  process.stdout.write(`JS134 focused regressions PASS\nEvidence: ${evidence}\n`);
}

try { main(); }
catch (error) {
  process.stderr.write(`${error.stack ?? error}\n`);
  process.exitCode = 1;
}
