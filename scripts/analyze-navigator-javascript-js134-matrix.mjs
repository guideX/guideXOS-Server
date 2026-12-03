import fs from 'node:fs/promises';
import path from 'node:path';

const js134Directory = path.resolve(process.argv[2] ?? '');
const js132SummaryPath = path.resolve(process.argv[3] ?? '');
const js133Directory = path.resolve(process.argv[4] ?? '');

function checkLines(output) {
  const lines = [];
  for (const line of output.split(/\r?\n/)) {
    const match = line.match(/\b(?:checks?|assertions?)\s*:\s*(\d+)\s*\/\s*(\d+)/i)
      ?? line.match(/(\d+)\s*\/\s*(\d+)\s*(?:checks?|assertions?)\b/i);
    if (match) lines.push({ passed: Number(match[1]), total: Number(match[2]), text: line.trim() });
  }
  return lines;
}

function sum(rows) {
  return rows.reduce((total, row) => ({
    passed: total.passed + row.passed,
    total: total.total + row.total,
    lines: total.lines + 1,
  }), { passed: 0, total: 0, lines: 0 });
}

async function readText(file) {
  try { return await fs.readFile(file, 'utf8'); }
  catch { return ''; }
}

async function main() {
  if (!process.argv[2] || !process.argv[3] || !process.argv[4])
    throw new Error('Usage: node analyze-navigator-javascript-js134-matrix.mjs <JS134 matrix dir> <JS132 summary.json> <JS133 matrix dir>');

  const batchFiles = ['batch-001.json', 'batch-032.json', 'batch-063.json', 'batch-094.json'];
  const batches = await Promise.all(batchFiles.map(async (name) =>
    JSON.parse(await fs.readFile(path.join(js134Directory, name), 'utf8'))));
  const currentRows = batches.flatMap((batch) => batch.results).sort((a, b) => a.index - b.index);
  if (currentRows.length !== 123 || new Set(currentRows.map((row) => row.index)).size !== 123)
    throw new Error(`Expected 123 unique lanes; found ${currentRows.length}.`);

  const js132 = JSON.parse(await fs.readFile(js132SummaryPath, 'utf8'));
  const js133Summary = JSON.parse(await fs.readFile(path.join(js133Directory,
    'matrix-summary.json'), 'utf8'));
  const currentByLane = [];
  for (const row of currentRows) {
    const laneName = `${String(row.index).padStart(3, '0')}-${row.script.replace(/^smoke-navigator-javascript-/i, '').replace(/\.ps1$/i, '')}`;
    const lanePath = path.join(js134Directory, laneName);
    const output = `${await readText(path.join(lanePath, 'test.stdout.log'))}\n${await readText(path.join(lanePath, 'test.stderr.log'))}`;
    const parsed = checkLines(output);
    currentByLane.push({ index: row.index, script: row.script,
      buildExitCode: row.buildExitCode, testExitCode: row.testExitCode,
      status: row.status, checkLines: parsed, totals: sum(parsed),
      evidenceDirectory: laneName });
  }

  const js133ByLane = [];
  for (const lane of js133Summary.laneResults) {
    const laneDirectory = path.join(js133Directory,
      `${String(js133Summary.laneResults.indexOf(lane) + 1).padStart(3, '0')}-${lane.lane.replace(/\.ps1$/i, '')}`);
    const output = `${await readText(path.join(laneDirectory, 'stdout.log'))}\n${await readText(path.join(laneDirectory, 'stderr.log'))}`;
    const parsed = checkLines(output);
    js133ByLane.push({ index: js133ByLane.length + 1, script: lane.lane,
      status: lane.status, assertionCountReportedBySavedSummary:
        lane.assertionCountReported, checkLines: parsed, totals: sum(parsed),
      evidenceDirectory: path.basename(laneDirectory) });
  }

  const js132ByLane = js132.lanes.map((lane) => {
    const checks = (lane.parsedCheckLines ?? []).map((row) => ({
      passed: Number(row.passed), total: Number(row.total), text: null,
    }));
    return { index: lane.index, script: lane.script, status: lane.status,
      checkLines: checks, totals: sum(checks),
      evidenceDirectory: lane.evidenceDirectory };
  });

  const compareByScript = (left, right) => {
    const rightMap = new Map(right.map((row) => [row.script, row]));
    return left.map((row) => {
      const other = rightMap.get(row.script);
      return { index: row.index, script: row.script,
        leftPassed: row.totals.passed, leftTotal: row.totals.total,
        leftLines: row.totals.lines,
        rightPassed: other?.totals.passed ?? null,
        rightTotal: other?.totals.total ?? null,
        rightLines: other?.totals.lines ?? null,
        same: other != null && row.totals.passed === other.totals.passed &&
          row.totals.total === other.totals.total && row.totals.lines === other.totals.lines,
      };
    });
  };
  const comparisons = {
    js132VsJs133: compareByScript(js132ByLane, js133ByLane),
    js133VsJs134: compareByScript(js133ByLane, currentByLane),
    js132VsJs134: compareByScript(js132ByLane, currentByLane),
  };

  const allPass = currentByLane.every((row) => row.status === 'PASS' &&
    row.buildExitCode === 0 && row.testExitCode === 0);
  if (!allPass) throw new Error('At least one JS134 matrix lane or process exit failed.');
  const summary = {
    status: 'Passed',
    laneCount: currentByLane.length,
    passedLanes: currentByLane.filter((row) => row.status === 'PASS').length,
    failedOrIndeterminateLanes: currentByLane.filter((row) => row.status !== 'PASS').length,
    reportedAssertionLanes: currentByLane.filter((row) => row.totals.lines > 0).length,
    reportedAssertions: sum(currentByLane.flatMap((row) => row.checkLines)),
    processResultsVerified: true,
    runner: 'Node direct translation of the primary g++ command in each checked-in smoke wrapper; supplemental PowerShell-only checks were excluded.',
    js132Baseline: {
      laneCount: js132.laneCount,
      passed: js132.passed,
      rawCheckLines: js132.checkOutputLines,
      reportedAssertions: { passed: js132.reportedPassed, total: js132.reportedTotal },
    },
    js133Baseline: {
      laneCount: js133Summary.laneCount,
      passed: js133Summary.passedLanes,
      assertionLanes: js133Summary.assertionLanes,
      reportedAssertions: { passed: js133Summary.reportedAssertionsPassed,
        total: js133Summary.reportedAssertionsTotal },
      rawStdoutCheckLines: sum(js133ByLane.flatMap((row) => row.checkLines)),
      rawAssertionLanes: js133ByLane.filter((row) => row.totals.lines > 0).length,
      rawCheckLanesOmittedBySavedSummary: js133ByLane.filter((row) =>
        row.totals.lines > 0 && !row.assertionCountReportedBySavedSummary).map((row) => ({
          script: row.script, rawLines: row.totals.lines,
          rawPassed: row.totals.passed, rawTotal: row.totals.total,
        })),
    },
    discrepancies: Object.fromEntries(Object.entries(comparisons).map(([name, rows]) =>
      [name, rows.filter((row) => !row.same)])),
    batches: batches.map((batch) => ({ start: batch.start, end: batch.end,
      total: batch.total, passed: batch.passed,
      failedOrUnqualified: batch.failedOrUnqualified })),
  };
  await fs.writeFile(path.join(js134Directory, 'matrix-summary.json'),
    `${JSON.stringify(summary, null, 2)}\n`);
  await fs.writeFile(path.join(js134Directory, 'matrix-lane-assertion-comparison.json'),
    `${JSON.stringify({ js132ByLane, js133ByLane, js134ByLane: currentByLane,
      comparisons }, null, 2)}\n`);
  process.stdout.write(`${JSON.stringify(summary, null, 2)}\n`);
}

main().catch((error) => {
  process.stderr.write(`${error.stack ?? error}\n`);
  process.exitCode = 1;
});
