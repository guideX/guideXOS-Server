# S22R40 managed qualification

S22R40_PROTECTED_APPLICATION_PILOT_ACCEPTED

The qualified build source is `35f7eddd5c58306686b9b99df9ce8041b36fd7b0`.
The diagnostic ISO SHA-256 is
`4822cdbb8d5a4796b199b19211c5a6d4db8cc675e7aac00b10eec2b8cc774efb`.
The later documentation commit preserves this build provenance.

## Results

| Gate | FXSAVE | XSAVE | Evidence |
| --- | --- | --- | --- |
| A?B | PASS | PASS | Application ID launch, pinned admission, CPL3 exit and task-owned entry stack |
| C?D | PASS | PASS | Manifest displayed; 56 successful reads and 64 bounded output calls per run |
| E | PASS | PASS | Eight undeclared resource denials and eight retired handle rejections per run |
| F | PASS | PASS | Separate CR3 and private frames; four live cross-owner handle rejections per run |
| G | PASS | PASS | CPL3 guard read, selective reap and survivor continuation |
| H | PASS | PASS | Cancellation, selective reap and survivor continuation |
| I | PASS | PASS | Normal exit and second application launch |
| J | PASS | PASS | Desktop startup, F12 shortcut, mapped PS/2 movement and PIT heartbeats |
| K | PASS | PASS | Frame accounting returned to baseline and zero open service handles |

Each profile used a managed QAC reservation and its own disposable data image.
Both reservations exited with code 0 after owned QMP quit. The source data image
remained unchanged. The serial logs and QMP transcripts are in the external
qualification inventory under `D:/CodexArtifacts/S22R40/final`.

## Builds and hosted regression

The Public Preview default build and diagnostic build passed kernel symbol
audits. The default kernel has no Manifest Viewer launch symbol. The diagnostic
kernel contains it. Hosted checks passed for the S22R34 processor state,
S22R35 exception recovery, S22R36 protected services, S22R37 ELF parser and
memory foundation, S22R38 execution contract and S22R39 service fixture.
The S22R40 image hash and execution contract also passed.

The S22R39 recovery bundle and all 79 entries in its final qualification
inventory were verified. Live GitHub main was
`798ba6aa64aa510e293937c2088c6495864942e4` during preflight.

## Remaining limits

The launch selector is enabled only in the explicit diagnostic build.
Interaction is serial output, with qualification initiated by the launch ID.
The fixed image, address layout, resource grant and exit instruction remain
pinned. General protected application admission, graphical services, dynamic
linking, TLS, SMP and production migration remain unqualified.
