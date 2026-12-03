import { spawnSync } from 'node:child_process';
import { existsSync, mkdirSync, writeFileSync } from 'node:fs';
import path from 'node:path';
import { fileURLToPath } from 'node:url';

const root = path.resolve(path.dirname(fileURLToPath(import.meta.url)), '..');
const evidence = path.resolve(process.argv[2] ?? '');
const compiler = 'C:\\mingw64\\bin\\x86_64-w64-mingw32-g++.exe';
const flags = ['-std=c++17', '-O2', '-Wall', '-Wextra', '-Werror', '-pedantic',
  '-fno-omit-frame-pointer', '-finstrument-functions', '-iquote', '.'];
const defines = ['-DGXOS_BARE_METAL', '-DGXOS_RELATIVE_SELECTOR_DIAGNOSTICS',
  '-DGXOS_JAVASCRIPT_LIFETIME_DIAGNOSTICS',
  '-DGXOS_JAVASCRIPT_TEST_FAILURE_INJECTION'];
const linkSources = [
  'tests/navigator_javascript_js134_hosted_stack_harness.cpp',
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

  const testObject = path.join(evidence, 'js110-test.o');
  const testArgs = [...flags, ...defines, '-Dmain=navigator_javascript_js110_test_entry',
    '-c', 'tests/navigator_javascript_js110_test.cpp', '-o', testObject];
  writeFileSync(path.join(evidence, 'test-compile-command.json'),
    `${JSON.stringify({ executable: compiler, args: testArgs }, null, 2)}\n`);
  run('test-compile', compiler, testArgs, root);

  const executable = path.join(evidence, 'js134-hosted-stack-harness.exe');
  const linkArgs = [...flags, '-Wno-unused-parameter',
    '-Wno-missing-field-initializers', '-Wno-unused-function', ...defines,
    ...linkSources, testObject, '-o', executable];
  writeFileSync(path.join(evidence, 'link-command.json'),
    `${JSON.stringify({ executable: compiler, args: linkArgs }, null, 2)}\n`);
  run('link', compiler, linkArgs, root);
  const output = run('hosted-stack-harness-run', executable, [], root);
  if (!output.includes('JS134 hosted JS110 guarded stack PASS') ||
      !output.includes('js110_test_exit=0'))
    throw new Error('Hosted stack harness did not report a verified pass.');
  writeFileSync(path.join(evidence, 'qualification.json'),
    `${JSON.stringify({ status: 'Passed', compiler, version, target,
      flags, reservedStackBytes: 1024 * 1024, guardRequired: true,
      forcedOverflow: false }, null, 2)}\n`);
  process.stdout.write(`JS134 hosted guarded-stack qualification PASS\nEvidence: ${evidence}\n`);
}

try { main(); }
catch (error) {
  process.stderr.write(`${error.stack ?? error}\n`);
  process.exitCode = 1;
}
