import { spawnSync } from 'node:child_process';
import { existsSync, mkdirSync, readdirSync, readFileSync, writeFileSync } from 'node:fs';
import path from 'node:path';
import { fileURLToPath } from 'node:url';

const root = path.resolve(path.dirname(fileURLToPath(import.meta.url)), '..');
const evidence = path.resolve(process.argv[2] ?? '');
const compiler = 'C:\\mingw64\\bin\\x86_64-w64-mingw32-g++.exe';
const runJs137EvaluatorCases =
  process.env.GXOS_JS137_EVALUATOR_TESTS === '1';
const runJs138HostedCases =
  process.env.GXOS_JS138_HOSTED_TESTS === '1';
const baseFlags = ['-std=c++17', '-O2', '-Wall', '-Wextra', '-Werror',
  '-pedantic', '-fno-omit-frame-pointer', '-finstrument-functions',
  '-fstack-usage', '-fcallgraph-info=su', '-Wno-unused-parameter',
  '-Wno-missing-field-initializers', '-Wno-unused-function',
  '-iquote', '.', '-iquote', 'tests'];
const defines = ['-DGXOS_BARE_METAL', '-DGXOS_RELATIVE_SELECTOR_DIAGNOSTICS',
  '-DGXOS_JAVASCRIPT_LIFETIME_DIAGNOSTICS',
  '-DGXOS_JAVASCRIPT_TEST_FAILURE_INJECTION',
  '-DGXOS_JS135_MEMORY_DIAGNOSTICS'];
if (runJs138HostedCases)
  defines.push('-DGXOS_JS138_TEST_WINDOWS_STACK_ADMISSION');
const sources = [
  'tests/navigator_javascript_js135_hosted_stack_harness.cpp',
  'tests/navigator_javascript_js135_reentrant_test.cpp',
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

function run(label, executable, args, cwd, timeout = 180_000) {
  const result = spawnSync(executable, args, {
    cwd, encoding: 'utf8', timeout, maxBuffer: 32 * 1024 * 1024,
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

function metric(text, name) {
  const match = text.match(new RegExp(`^${name}=(.+)$`, 'm'));
  return match?.[1] ?? null;
}

function compileHarness() {
  const objectDir = path.join(evidence, 'objects');
  mkdirSync(objectDir, { recursive: true });
  const objects = [];
  const flags = [...baseFlags, ...defines];
  for (const source of sources) {
    const base = path.basename(source, path.extname(source));
    const object = path.join(objectDir, `${base}.o`);
    const args = [...flags, '-c', source, '-o', object];
    writeFileSync(path.join(objectDir, `${base}.compile-command.json`),
      `${JSON.stringify({ executable: compiler, args }, null, 2)}\n`);
    run(`${base}-compile`, compiler, args, root, 600_000);
    objects.push(object);
  }
  const executable = path.join(evidence,
    'navigator_javascript_js135_reentrant.exe');
  const linkArgs = [...baseFlags, ...defines, '-static-libstdc++',
    '-static-libgcc', ...objects, '-o', executable];
  writeFileSync(path.join(evidence, 'link-command.json'),
    `${JSON.stringify({ executable: compiler, args: linkArgs }, null, 2)}\n`);
  run('link', compiler, linkArgs, root, 600_000);
  return executable;
}

function runCase(executable, caseId, stackBytes, label) {
  const output = run(label, executable,
    [String(caseId), String(stackBytes)], root, 150_000);
  const qualification = caseId >= 10 ? 'JS138' :
    (caseId >= 7 ? 'JS137' : 'JS135');
  const success = output.includes(`${qualification} guarded hosted case PASS`) &&
    metric(output, 'process_exit') === '0' &&
    metric(output, 'case_exit') === '0' &&
    metric(output, 'guard_page_verified') === 'true' &&
    metric(output, 'forced_stack_overflow') === 'false';
  if (!success) throw new Error(`${label} omitted guarded PASS evidence`);
  const checks = Number(metric(output, 'checks'));
  const failures = Number(metric(output, 'check_failures'));
  if (!Number.isInteger(checks) || failures !== 0)
    throw new Error(`${label} reported ${failures} failed checks`);
  return {
    label,
    caseId,
    requestedStackBytes: stackBytes,
    checks,
    processExit: 0,
    observedStackBytes: Number(metric(output,
      'instrumented_stack_high_water_bytes')),
    observedMarginBytes: Number(metric(output,
      'observed_stack_margin_bytes')),
    trackedHeapPeakBytes: Number(metric(output, 'tracked_heap_peak_bytes')),
    trackedHeapCurrentBytesAtExit: Number(metric(output,
      'tracked_heap_current_bytes')),
    trackedAllocationCount: Number(metric(output,
      'tracked_heap_allocation_count')),
    trackedFreeCount: Number(metric(output, 'tracked_heap_free_count')),
    output,
  };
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

  const executable = compileHarness();
  const results = [];
  if (runJs138HostedCases) {
    results.push(runCase(executable, 10, 1024 * 1024,
      'injected-stack-admission-1m'));
    results.push(runCase(executable, 11, 1024 * 1024,
      'thread-ownership-and-shutdown-1m'));
    results.push(runCase(executable, 12, 1024 * 1024,
      'windows-stack-bounds-admission-1m'));
  } else if (runJs137EvaluatorCases) {
    results.push(runCase(executable, 7, 1024 * 1024,
      'left-deep-evaluator-1m'));
    results.push(runCase(executable, 8, 1024 * 1024,
      'nested-statement-evaluator-1m'));
    results.push(runCase(executable, 9, 1024 * 1024,
      'hostadapter-reentry-evaluator-1m'));
  } else {
    results.push(runCase(executable, 1, 256 * 1024, 'semantics-256k'));
    const parse1m = runCase(executable, 2, 1024 * 1024, 'nested-parse-1m');
    results.push(parse1m);
    if (parse1m.observedStackBytes + 64 * 1024 < 512 * 1024) {
      results.push(runCase(executable, 2, 512 * 1024, 'nested-parse-512k'));
    }
    const stringify1m = runCase(executable, 3, 1024 * 1024,
      'nested-stringify-1m');
    results.push(stringify1m);
    if (stringify1m.observedStackBytes + 64 * 1024 < 512 * 1024) {
      results.push(runCase(executable, 3, 512 * 1024,
        'nested-stringify-512k'));
    }
    results.push(runCase(executable, 4, 512 * 1024, 'nested-error-512k'));
    results.push(runCase(executable, 5, 256 * 1024, 'repeated-parse-256k'));
    const deepSerializer1m = runCase(executable, 6, 1024 * 1024,
      'deep-hosted-serializer-1m');
    results.push(deepSerializer1m);
    if (deepSerializer1m.observedStackBytes + 64 * 1024 < 8 * 1024 * 1024) {
      results.push(runCase(executable, 6, 8 * 1024 * 1024,
        'deep-hosted-serializer-8m'));
    }
  }

  const stackUsage = readdirSync(path.join(evidence, 'objects'),
      { withFileTypes: true })
    .filter((entry) => entry.isFile() && entry.name.endsWith('.su'))
    .map((entry) => readFileSync(path.join(evidence, 'objects', entry.name), 'utf8'))
    .join('');
  writeFileSync(path.join(evidence, 'stack-usage.txt'), stackUsage);
  const targetFrames = stackUsage.split(/\r?\n/).filter((line) =>
    /Evaluator|parseValue|revivePortableJson|serializePortableJson|emitValue|invokeJsonCallback|invokeFunction|invokeNative|parseJson|stringifyJson|evalExpression|evalStatement/.test(line));
  writeFileSync(path.join(evidence, 'target-stack-frames.txt'),
    `${targetFrames.join('\n')}\n`);
  const summary = {
    status: 'Passed',
    compiler,
    compilerVersion: version,
    target,
    language: 'C++17',
    flags: [...baseFlags, ...defines, '-static-libstdc++', '-static-libgcc'],
    cases: results.map(({ output, ...record }) => record),
    instrumentation: {
      tracked: 'C++ global new/delete blocks requested from MinGW CRT malloc, including instrumentation header and alignment slack',
      excluded: 'direct malloc/free calls not routed through C++ new, Windows heap/runtime internals, mappings, thread stack reservation, and third-party DLL allocations',
      reallocationCount: 'not globally classifiable; operation-owned fixed JSON scratch vectors allocate once per lifetime and do not grow after resize',
      stackInstrumentation: 'GCC -finstrument-functions RSP high-water on dedicated Windows thread with verified OS guard page',
    },
  };
  writeFileSync(path.join(evidence, 'qualification.json'),
    `${JSON.stringify(summary, null, 2)}\n`);
  const qualificationName = runJs138HostedCases
    ? 'JS138 hosted safety'
    : (runJs137EvaluatorCases ? 'JS137 evaluator' : 'JS135 reentrant');
  process.stdout.write(`${qualificationName} hosted stack and memory qualification PASS\n`);
  process.stdout.write(`case_runs=${results.length}\n`);
  for (const result of summary.cases) {
    process.stdout.write(`${result.label}: checks=${result.checks} stack=${result.observedStackBytes} margin=${result.observedMarginBytes} heap_peak=${result.trackedHeapPeakBytes}\n`);
  }
  process.stdout.write(`Evidence: ${evidence}\n`);
}

try { main(); }
catch (error) {
  process.stderr.write(`${error.stack ?? error}\n`);
  process.exitCode = 1;
}
