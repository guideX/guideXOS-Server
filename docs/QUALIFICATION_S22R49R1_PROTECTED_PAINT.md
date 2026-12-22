# S22R49R1 protected Paint qualification

Outcome `S22R49R1_PROTECTED_PAINT_ACCEPTED`.

Both profiles ran the exact ISO identified in the release note. The runtime
and pinned ELF are unchanged from S22R49. The compiled runtime source was
`be2161b6e297e6915e15b8e06869a4ddbe1288cc`. Subsequent changes through
`b5e69d62567d0bfeffcfd546a354c3cffdab2527` affected documentation, evidence and
the guest harness. This revision changes the harness and adds evidence.

## Guest results

| Gate | FXSAVE | XSAVE | Evidence |
| --- | --- | --- | --- |
| A | Pass | Pass | F10 launch and CPL3 denial marker |
| B–C | Pass | Pass | Canvas coordinates and connected horizontal and vertical stroke legs |
| D–E | Pass | Pass | Local erase and full canvas equality after clear |
| F–G | Pass | Pass | P/E/C controls, close and fault keys, edge drag and unchanged exterior |
| H–J | Pass | Pass | Move, expose, independent marks and focus routing |
| K–L | Pass | Pass | Reduced-grant denial and cross-owner denial |
| M | Pass | Pass | Invalid user buffer probe and stale resource access after reaping |
| N–P | Pass | Pass | Controlled fault, title-bar cancellation, survivor input, close and relaunch |
| Q | Pass | Pass | Repeated launches and cleanup with baseline-restored accounting |
| R | Pass | Pass | Legacy Explorer mouse and keyboard selection, advancing PIT heartbeat |

The CPU diagnostics report FXSAVE with XSAVE disabled for the first run and
XSAVE with XCR0 `0x7` for the second. Each run launched four Paint instances,
including the concurrent peer and the faulted task. The final accounting
returned to baseline. The guest tests exercise the invalid-buffer and
cross-owner window probes. Stale window generations and handle bounds also
have hosted contract coverage. The guest stale-access marker exercises the
protected resource service.

Per-profile summaries, selected screenshots and serial excerpts are in
`docs/evidence/s22r49r1`. Full serial and QMP logs and original screenshots
are in the external delivery. Each QAC reservation was verified as owned,
closed through its QMP connection and released with client exit code zero.
The source data image remained unchanged. Final QAC status, list and queue
are recorded in each summary.

## Hosted and build verification

All 20 hosted checks passed. They cover authenticated ELF admission, W^X,
protected mappings and syscall contracts, grants, ownership, input queues,
and Paint behavior. The default kernel and loader build receipts and the
diagnostic build receipts were reverified against their artifact hashes.
The default kernel uses only the Public Preview security profile. The
diagnostic ISO boot image, 16 FAT files and embedded Paint ELF were verified.
The existing builds were reused because runtime source was unchanged.

See `SCREENSHOT_S22R49R1_PROTECTED_PAINT.md` for the historical screenshot
discrepancy and the limits of that investigation.
