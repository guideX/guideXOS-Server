import { spawnSync } from 'node:child_process';
import { createHash } from 'node:crypto';
import { existsSync, mkdirSync, readFileSync, readdirSync, statSync, writeFileSync } from 'node:fs';
import path from 'node:path';
import { fileURLToPath } from 'node:url';

const scriptDir = path.dirname(fileURLToPath(import.meta.url));
const root = path.resolve(scriptDir, '..');
const evidence = path.resolve(process.argv[2] ?? '');
const compiler = 'C:\\mingw64\\bin\\x86_64-w64-mingw32-g++.exe';
const toolRoot = 'C:\\mingw64\\x86_64-w64-mingw32\\bin';
const linker = path.join(toolRoot, 'ld.exe');
const archiver = path.join(toolRoot, 'ar.exe');
const nm = path.join(toolRoot, 'nm.exe');
const objdump = path.join(toolRoot, 'objdump.exe');
const sources = [
  'navigator_javascript/lexer.cpp',
  'navigator_javascript/ast.cpp',
  'navigator_javascript/parser.cpp',
  'navigator_javascript/value.cpp',
  'navigator_javascript/environment.cpp',
  'navigator_javascript/object_storage.cpp',
  'tests/navigator_javascript_js131_resource_readiness_anchor.cpp',
  'tests/navigator_javascript_js132_freestanding_run_anchor.cpp',
  'tests/navigator_javascript_js133_shared_reviver_anchor.cpp',
];
const flags = [
  '-std=c++17', '-ffreestanding', '-O2', '-Wall', '-Wextra', '-Werror',
  '-pedantic', '-fno-exceptions', '-fno-rtti', '-nostdlib', '-nostdinc++',
  '-fno-builtin', '-DNDEBUG', '-DGXOS_BARE_METAL',
  '-DGXOS_NAVIGATOR_FRONTEND_FREESTANDING', '-m64', '-mcmodel=large',
  '-mno-red-zone', '-mno-mmx', '-mno-sse', '-mno-sse2', '-fno-pic',
  '-fno-pie', '-fno-PIC', '-fno-PIE', '-mno-stack-arg-probe',
  '-fno-stack-check', '-fno-stack-protector', '-fno-use-cxa-atexit',
  '-fstack-usage', '-D__x86_64__',
];

function run(label, executable, args, cwd = root, timeout = 300_000) {
  const result = spawnSync(executable, args, {
    cwd,
    encoding: 'utf8',
    timeout,
    maxBuffer: 48 * 1024 * 1024,
    windowsHide: true,
  });
  const stdout = result.stdout ?? '';
  const stderr = result.stderr ?? '';
  writeFileSync(path.join(evidence, `${label}.stdout.log`), stdout);
  writeFileSync(path.join(evidence, `${label}.stderr.log`), stderr);
  const exitCode = result.status ?? (result.error ? 124 : 1);
  writeFileSync(path.join(evidence, `${label}.exit-code.txt`), `${exitCode}\n`);
  if (result.error || exitCode !== 0) {
    throw new Error(`${label} failed (exit ${exitCode}): ${result.error?.message ?? ''}`);
  }
  return stdout;
}

function allFiles(directory) {
  const result = [];
  for (const item of readdirSync(directory, { withFileTypes: true })) {
    const fullPath = path.join(directory, item.name);
    if (item.isDirectory()) result.push(...allFiles(fullPath));
    else result.push(fullPath);
  }
  return result;
}

function requireText(text, fragment, label) {
  if (!text.includes(fragment)) throw new Error(`${label} is missing: ${fragment}`);
}

function main() {
  if (!process.argv[2]) throw new Error('Pass a new, empty external evidence directory.');
  if (existsSync(evidence)) throw new Error(`Refusing to overwrite evidence: ${evidence}`);
  for (const file of [compiler, linker, archiver, nm, objdump]) {
    if (!existsSync(file)) throw new Error(`Required tool was not found: ${file}`);
  }
  mkdirSync(path.join(evidence, 'objects'), { recursive: true });

  const version = run('compiler-version', compiler, ['-dumpfullversion']).trim();
  const target = run('compiler-target', compiler, ['-dumpmachine']).trim();
  if (version !== '15.2.0' || target !== 'x86_64-w64-mingw32') {
    throw new Error(`Unexpected compiler profile: GCC ${version}, ${target}`);
  }
  const cppInclude = `C:\\mingw64\\include\\c++\\${version}`;
  const targetCppInclude = path.join(cppInclude, target);
  const compileFlags = [...flags, '-isystem', cppInclude, '-isystem', targetCppInclude, '-iquote', '.'];
  writeFileSync(path.join(evidence, 'toolchain-and-source.txt'),
    `compiler=${compiler}\nversion=${version}\ntarget=${target}\nstandard=C++17\nflags=${compileFlags.join(' ')}\nsources=${sources.join(', ')}\n`);

  const objects = [];
  for (const source of sources) {
    const base = path.basename(source, path.extname(source));
    const object = path.join(evidence, 'objects', `${base}.o`);
    run(`${base}-compile`, compiler, [...compileFlags, '-c', source, '-o', object]);
    objects.push(object);
  }

  const component = path.join(evidence, 'js134-portable-interpreter-core.o');
  run('relocatable-link', linker, ['-r', '--no-undefined', ...objects, '-o', component]);
  const archive = path.join(evidence, 'js134-portable-interpreter-core.a');
  run('static-archive', archiver, ['rcs', archive, component]);
  const format = run('object-format', objdump, ['-f', component]);
  const sections = run('sections', objdump, ['-h', component]);
  const symbols = run('defined-symbols', nm, ['-g', '-C', '--defined-only', component]);
  const allSymbols = run('all-symbols', nm, ['-C', component]);
  const undefinedSymbols = run('undefined-symbols', nm, ['-u', '-C', component]);
  const archiveUndefined = run('archive-undefined-symbols', nm, ['-u', '-C', archive]);
  const unresolvedCount = undefinedSymbols.split(/\r?\n/)
    .filter((line) => /^\s+U\s+\S/.test(line)).length;
  const archiveUnresolvedCount = archiveUndefined.split(/\r?\n/)
    .filter((line) => /^\s+U\s+\S/.test(line)).length;
  const definedText = symbols;
  const symbolText = allSymbols;

  if (!/pe-x86-64|pei-x86-64/.test(format)) throw new Error('Object is not AMD64 PE/COFF.');
  if (/\.tls|\.CRT|\.ctors|\.init_array/.test(sections)) throw new Error('TLS/constructor section found.');
  if (unresolvedCount || archiveUnresolvedCount) throw new Error('Undefined symbols remain.');
  for (const entry of [
    'gxos_js130_portable_json_callbacks_probe',
    'gxos_js131_json_readiness_probe',
    'gxos_js132_portable_run_entry',
    'gxos_js133_shared_reviver_probe',
    'gxos_js130_invoke_callable_entry',
  ]) requireText(definedText, entry, 'defined symbol list');
  for (const entry of [
    'parsePortableJsonBinary64',
    'PortableExecutionCoreImpl<true>::machineRunExpression',
    'invokePortableJsonCallback',
    'gxos_js132_portable_run_entry',
    'revivePortableJson',
    'snapshotOwnEnumerableStringProperties',
    'gxos_js130_invoke_callable_entry',
  ]) requireText(symbolText, entry, 'component symbols');
  if (/std::|__cxa|__gxx|operator new|operator delete|_tls|__imp_|malloc|free|_Unwind|__udivti3|__divti3/.test(symbolText)) {
    throw new Error('Hosted/runtime/heap/unwind symbol found.');
  }
  if (/executeStatement|supportsStatement/.test(symbolText)) {
    throw new Error('Legacy recursive evaluator symbol found in the run entry.');
  }

  const stackFiles = allFiles(path.join(evidence, 'objects')).filter((file) => file.endsWith('.su'));
  const stackUsage = stackFiles.map((file) => readFileSync(file, 'utf8')).join('');
  writeFileSync(path.join(evidence, 'stack-usage.txt'), stackUsage);
  writeFileSync(path.join(evidence, 'target-stack-frames.txt'),
    `${stackUsage.split(/\r?\n/).filter((line) =>
      /parsePortableJsonBinary64|parseValue\(|revivePortableJson|invokeReviverCallback|gxos_js130_invoke_callable_entry|invokeCallable|runExecutionMachine|machineRunExpression|preflightAst|parseAssignmentExpression|parseUnaryExpression/.test(line)).join('\n')}\n`);

  const head = spawnSync('git', ['rev-parse', 'HEAD'], { cwd: root, encoding: 'utf8' }).stdout.trim();
  const bytes = statSync(component).size;
  const sha256 = createHash('sha256').update(readFileSync(component)).digest('hex');
  const summary = {
    status: 'Passed',
    sourceHead: head,
    compiler,
    compilerVersion: version,
    target,
    languageStandard: 'C++17',
    sources,
    component,
    archive,
    componentBytes: bytes,
    componentSha256: sha256,
    undefinedSymbolCount: unresolvedCount,
    archiveUndefinedSymbolCount: archiveUnresolvedCount,
    prohibitedSymbolsFound: false,
    tlsOrConstructorSectionFound: false,
    staticAssertions: 'Value 16 B; Token 56 B; AstNode 128 B; call frame 80 B; execution frame 112 B; reviver frame 144 B; JSON traversal ABI 96 B; snapshot entry ABI 12 B',
    logicalCallDepth: 64,
    executionFrameCapacity: 4096,
    argumentValueCapacity: 512,
    jsonInputCapacityBytes: 65536,
    jsonOutputCapacityBytes: 65536,
    guestExecution: false,
    reviverTraversalIncluded: true,
    stackUsageFiles: stackFiles.map((file) => path.relative(evidence, file)),
  };
  writeFileSync(path.join(evidence, 'qualification.json'), `${JSON.stringify(summary, null, 2)}\n`);
  process.stdout.write(`JS134 AMD64 freestanding dependency audit PASS\ncomponent_bytes=${bytes}\ncomponent_sha256=${sha256}\nundefined_symbols=0\nEvidence: ${evidence}\n`);
}

try {
  main();
} catch (error) {
  process.stderr.write(`${error.stack ?? error}\n`);
  process.exitCode = 1;
}
