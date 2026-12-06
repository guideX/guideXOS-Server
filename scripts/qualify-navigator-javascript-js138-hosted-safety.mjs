// Reuse the guarded Windows stack runner and source set from JS135/JS137;
// JS138 contributes focused injected-budget and ownership/shutdown cases.
process.env.GXOS_JS138_HOSTED_TESTS = '1';
await import('./qualify-navigator-javascript-js135-reentrant.mjs');
