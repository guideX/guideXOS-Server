import { spawnSync } from 'node:child_process';
import { existsSync, mkdirSync, writeFileSync } from 'node:fs';
import path from 'node:path';
import { fileURLToPath } from 'node:url';

const root = path.resolve(path.dirname(fileURLToPath(import.meta.url)), '..');
const evidence = path.resolve(process.argv[2] ?? '');
const compiler = 'C:\\mingw64\\bin\\x86_64-w64-mingw32-g++.exe';
const strictFlags = ['-std=c++17', '-Wall', '-Wextra', '-Werror', '-pedantic',
  '-iquote', '.'];
const defines = ['-DGXOS_BARE_METAL', '-DGXOS_RELATIVE_SELECTOR_DIAGNOSTICS',
  '-DGXOS_JAVASCRIPT_LIFETIME_DIAGNOSTICS',
  '-DGXOS_JAVASCRIPT_TEST_FAILURE_INJECTION'];
const linkFlags = [...strictFlags, '-Wno-unused-parameter',
  '-Wno-missing-field-initializers', '-Wno-unused-function', '-O2', ...defines];
const sharedSources = [
  'guide_web_html_parser.cpp',
  'navigator_javascript/value.cpp',
  'navigator_javascript/host.cpp',
  'navigator_javascript/environment.cpp',
  'navigator_javascript/runtime.cpp',
  'navigator_javascript/object_storage.cpp',
  'navigator_javascript/ast.cpp',
  'navigator_javascript/lexer.cpp',
  'navigator_javascript/parser.cpp',
  'navigator_javascript/navigator_script_host.cpp',
];
const tests = [
  { name: 'js109', source: 'tests/navigator_javascript_js109_test.cpp',
    summary: /^Navigator JavaScript JS109 checks: \d+\/\d+ passed$/m },
  { name: 'js110', source: 'tests/navigator_javascript_js110_test.cpp',
    summary: /^Navigator JavaScript JS110 checks: \d+\/\d+ passed$/m },
];

function run(label, executable, args, cwd) {
  const result = spawnSync(executable, args, {
    cwd, encoding: 'utf8', timeout: 600_000, maxBuffer: 32 * 1024 * 1024,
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
  for (const test of tests) {
    const strictArgs = [...strictFlags, ...defines, '-fsyntax-only', test.source,
      'navigator_javascript/runtime.cpp', 'navigator_javascript/ast.cpp',
      'navigator_javascript/parser.cpp', 'navigator_javascript/lexer.cpp',
      'navigator_javascript/environment.cpp'];
    writeFileSync(path.join(evidence, `${test.name}-strict-command.json`),
      `${JSON.stringify({ executable: compiler, args: strictArgs }, null, 2)}\n`);
    run(`${test.name}-strict`, compiler, strictArgs, root);

    const executable = path.join(evidence, `${test.name}.exe`);
    const linkArgs = [...linkFlags, test.source, ...sharedSources, '-o', executable];
    writeFileSync(path.join(evidence, `${test.name}-link-command.json`),
      `${JSON.stringify({ executable: compiler, args: linkArgs }, null, 2)}\n`);
    run(`${test.name}-link`, compiler, linkArgs, root);
    const output = run(`${test.name}-run`, executable, [], root);
    const match = output.match(test.summary);
    if (!match) throw new Error(`${test.name} output omitted its assertion summary.`);
    results.push({ name: test.name, summary: match[0].trim(), strictCompile: true,
      processExit: 0 });
  }
  writeFileSync(path.join(evidence, 'qualification.json'),
    `${JSON.stringify({ status: 'Passed', compiler, version, target,
      language: 'C++17', strictFlags, qualificationDefines: defines, results },
    null, 2)}\n`);
  process.stdout.write(`JS134 hosted regressions PASS\nEvidence: ${evidence}\n`);
}

try { main(); }
catch (error) {
  process.stderr.write(`${error.stack ?? error}\n`);
  process.exitCode = 1;
}
