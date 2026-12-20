# S22R42 qualification report

Outcome: `S22R42_PROTECTED_WINDOW_SERVICES_PARTIAL`.

Preflight baseline is `aab97dbc8af7400689192bc1331a34f3db1a609f` on
`codex/s22r41`. The S22R41 complete-history recovery bundle verified and lists
that exact commit; its 79-file qualification inventory passed SHA-256 checks.
Local `main` was `798ba6aa64aa510e293937c2088c6495864942e4`. Live GitHub main
could not be read: SSH returned `Permission denied (publickey)`. No credential
or remote protocol change was made. No AGENTS.md was found in the repository or
its parent locations.

Hosted checks passed for the candidate window predicates, S22R34 extended
state, S22R35 exception recovery, S22R36 protected resource syscall contract,
S22R37 ELF and memory foundation, S22R38 execution, S22R39 service fixture,
S22R40 pilot fixture, and S22R41 launch policy. These are hosted checks, not
guest execution. Candidate negative checks exercise owner and generation,
stale/forged values, quota bounds, invalid ranges, oversized surfaces and
overflowing rectangles. They do not exercise a live service or user page walk.
The context-switch, multitask scheduler, protected-task, task-termination,
timer-preemption and Native ELF security policy hosted regressions also passed.
Test outputs and executables were generated under `D:/CodexArtifacts/S22R42/hosted`.

Gates A through L remain unqualified: no S22R42 implementation or graphical
pilot exists yet. No S22R42 ISO or ISO SHA-256 exists. The S22R41 ISO is not an
S22R42 diagnostic image. No S22R42 default-off kernel/loader build, graphical
pilot build, ISO packaging, or managed guest session was run. Consequently QAC
availability and cleanup for this phase were not tested; no unrelated guest was
interrupted. FXSAVE and XSAVE graphical, isolation and lifecycle checks remain
pending for the exact final S22R42 ISO.
