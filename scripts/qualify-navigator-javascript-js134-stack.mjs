import { spawnSync } from 'node:child_process';
import { createHash } from 'node:crypto';
import { existsSync, mkdirSync, readFileSync, writeFileSync, readdirSync } from 'node:fs';
import path from 'node:path';
import { fileURLToPath } from 'node:url';

const scriptDir = path.dirname(fileURLToPath(import.meta.url));
const root = path.resolve(scriptDir, '..');
const evidence = path.resolve(process.argv[2] ?? '');
const compiler = 'C:\\mingw64\\bin\\x86_64-w64-mingw32-g++.exe';
const sources = [
  'tests/navigator_javascript_js132_stack_harness.cpp',
  'tests/navigator_javascript_js130_portable_json_callbacks_anchor.cpp',
  'tests/navigator_javascript_js131_resource_readiness_anchor.cpp',
  'tests/navigator_javascript_js133_shared_reviver_anchor.cpp',
  'navigator_javascript/value.cpp',
  'navigator_javascript/environment.cpp',
  'navigator_javascript/object_storage.cpp',
  'navigator_javascript/ast.cpp',
  'navigator_javascript/lexer.cpp',
  'navigator_javascript/parser.cpp',
];
const assembly = 'tests/navigator_javascript_js132_stack_switch.S';
const flags = [
  '-std=c++17', '-O2', '-Wall', '-Wextra', '-Werror', '-pedantic',
  '-fno-omit-frame-pointer', '-finstrument-functions', '-fstack-usage',
  '-iquote', '.', '-iquote', 'tests',
];

function execute(label, executable, args, cwd, timeout = 300_000) {
  const result = spawnSync(executable, args, {
    cwd,
    encoding: 'utf8',
    timeout,
    maxBuffer: 32 * 1024 * 1024,
    windowsHide: true,
  });
  writeFileSync(path.join(evidence, `${label}.stdout.log`), result.stdout ?? '');
  writeFileSync(path.join(evidence, `${label}.stderr.log`), result.stderr ?? '');
  const exitCode = result.status ?? (result.error ? 124 : 1);
  writeFileSync(path.join(evidence, `${label}.exit-code.txt`), `${exitCode}\n`);
  if (result.error || exitCode !== 0) {
    throw new Error(`${label} failed (exit ${exitCode}): ${result.error?.message ?? ''}`);
  }
  return result.stdout ?? '';
}

function flattenFiles(directory) {
  const files = [];
  for (const item of readdirSync(directory, { withFileTypes: true })) {
    const fullPath = path.join(directory, item.name);
    if (item.isDirectory()) files.push(...flattenFiles(fullPath));
    else files.push(fullPath);
  }
  return files;
}

function metric(text, name) {
  const match = text.match(new RegExp(`^${name}=(.+)$`, 'm'));
  return match ? Number(match[1]) : null;
}

function main() {
  if (!process.argv[2]) throw new Error('Pass a new, empty external evidence directory.');
  if (existsSync(evidence)) throw new Error(`Refusing to overwrite evidence: ${evidence}`);
  if (!existsSync(compiler)) throw new Error(`AMD64 compiler not found: ${compiler}`);
  mkdirSync(path.join(evidence, 'objects'), { recursive: true });

  const version = execute('compiler-version', compiler, ['-dumpfullversion'], root).trim();
  const target = execute('compiler-target', compiler, ['-dumpmachine'], root).trim();
  if (version !== '15.2.0' || target !== 'x86_64-w64-mingw32') {
    throw new Error(`Unexpected compiler profile: GCC ${version}, ${target}`);
  }

  const objects = [];
  for (const source of sources) {
    const base = path.basename(source, path.extname(source));
    const object = path.join(evidence, 'objects', `${base}.o`);
    execute(`${base}-compile`, compiler,
      [...flags, '-c', source, '-o', object], root);
    objects.push(object);
  }
  const assemblyObject = path.join(evidence, 'objects', 'stack-switch.o');
  execute('stack-switch-compile', compiler,
    ['-c', assembly, '-o', assemblyObject], root);
  objects.push(assemblyObject);

  const executable = path.join(evidence, 'navigator_javascript_js134_stack_harness.exe');
  execute('link', compiler, [...objects, '-o', executable], root);
  const harnessOutput = execute('stack-harness-run', executable, [], evidence);
  if (!harnessOutput.includes('JS134 controlled stack harness PASS')) {
    throw new Error('Stack harness did not report PASS.');
  }

  const stackUsage = flattenFiles(path.join(evidence, 'objects'))
    .filter((file) => file.endsWith('.su'))
    .map((file) => readFileSync(file, 'utf8'))
    .join('');
  writeFileSync(path.join(evidence, 'stack-usage.txt'), stackUsage);
  const targetFrames = stackUsage.split(/\r?\n/).filter((line) =>
    /parseAssignmentExpression|parseUnaryExpression|parsePrimaryExpression|parseValue\(|parsePortableJsonBinary64|ffc_parse_double|preflightAst|runExecutionMachine|machineRunExpression|revivePortableJson|invokeReviverCallback|gxos_js130_invoke_callable_entry/.test(line));
  writeFileSync(path.join(evidence, 'target-stack-frames.txt'), `${targetFrames.join('\n')}\n`);

  const pipelineText = readFileSync(path.join(evidence, 'stack-pipeline.txt'), 'utf8');
  const parserText = readFileSync(path.join(evidence, 'stack-parser.txt'), 'utf8');
  const stressText = readFileSync(path.join(evidence, 'stack-parser-assignment.txt'), 'utf8');
  const git = (args) => spawnSync('git', args, { cwd: root, encoding: 'utf8' }).stdout.trim();
  const patch = spawnSync('git', ['diff', '--binary', 'HEAD'], { cwd: root }).stdout ?? Buffer.alloc(0);
  const summary = {
    outcome: 'guarded hosted stack and resource cases passed',
    sourceHead: git(['rev-parse', 'HEAD']),
    branch: git(['branch', '--show-current']),
    workingTreeDiffSha256: createHash('sha256').update(patch).digest('hex'),
    compiler,
    compilerVersion: version,
    target,
    flags,
    sources: [...sources, assembly],
    pipeline: {
      usableStackBytes: metric(pipelineText, 'stack_usable_bytes'),
      guardPageBytes: metric(pipelineText, 'guard_page_bytes'),
      stackHighWaterBytes: metric(pipelineText, 'instrumented_stack_high_water_bytes'),
      callbacks: metric(pipelineText, 'shared_reviver_callbacks_invoked'),
      callDepthHighWater: metric(pipelineText, 'shared_reviver_callback_call_depth_high_water'),
      executionFrames: metric(pipelineText, 'shared_reviver_callback_execution_frame_high_water'),
      callbackArguments: metric(pipelineText, 'shared_reviver_callback_argument_high_water'),
      processExit: metric(pipelineText, 'process_exit'),
    },
    parser: {
      usableStackBytes: metric(parserText, 'stack_usable_bytes'),
      guardPageBytes: metric(parserText, 'guard_page_bytes'),
      stackHighWaterBytes: metric(parserText, 'instrumented_stack_high_water_bytes'),
      maxAcceptedParentheses: metric(parserText, 'parser_nested_parentheses_max_accepted'),
      boundaryError: metric(parserText, 'parser_nested_parentheses_boundary_error'),
      processExit: metric(parserText, 'process_exit'),
    },
    assignmentStress: {
      usableStackBytes: metric(stressText, 'stack_usable_bytes'),
      guardPageBytes: metric(stressText, 'guard_page_bytes'),
      stackHighWaterBytes: metric(stressText, 'instrumented_stack_high_water_bytes'),
      observedMarginBytes: metric(stressText, 'observed_stack_margin_bytes'),
      maxAcceptedAssignmentOperators: metric(stressText, 'parser_assignment_max_accepted_operators'),
      boundaryAssignmentOperators: metric(stressText, 'parser_assignment_boundary_operators'),
      boundaryError: metric(stressText, 'parser_assignment_boundary_error'),
      acceptedProgramExecuted: stressText.includes('parser_deep_execution_success=true'),
      recoverySucceeded: stressText.includes('parser_recovery_success=true'),
      processExit: metric(stressText, 'process_exit'),
    },
    forcedStackOverflow: false,
    guestExecution: false,
  };
  writeFileSync(path.join(evidence, 'qualification.json'),
    `${JSON.stringify(summary, null, 2)}\n`);
  writeFileSync(path.join(evidence, 'toolchain-and-source.txt'),
    `source_head=${summary.sourceHead}\nbranch=${summary.branch}\ncompiler=${compiler}\nversion=${version}\ntarget=${target}\nflags=${flags.join(' ')}\nsources=${summary.sources.join(', ')}\nworking_tree_diff_sha256=${summary.workingTreeDiffSha256}\n`);
  process.stdout.write(`JS134 guarded AMD64 stack qualification PASS\nEvidence: ${evidence}\n`);
}

try {
  main();
} catch (error) {
  process.stderr.write(`${error.stack ?? error}\n`);
  process.exitCode = 1;
}
