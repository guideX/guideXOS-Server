# S22R44 qualification

The qualified source is 76609b19cb5e89dc07e6ad0dc6c23196e787051e.
The diagnostic ISO SHA-256 is
6a21a4aa5b14d788c37c76ca16a754081a14a1d066a35aa070c03f8866dba72b.
The embedded Counter SHA-256 is
014a2994d227c83792a42edfa9a3c859cbf08a1d2f7c0f6c0bde250931d69792.
Both builds used AMD64 and ServerV03PublicPreviewPacManOnly.
The diagnostic build explicitly enabled S22R36, S22R38, S22R40, S22R42,
S22R43 and S22R43R2 security diagnostics. Production diagnostics remain off.

## Evidence scope

| Stage | Supported claim |
| --- | --- |
| S22R38 | Fixed authenticated ELF CPL3 entry, scheduling, exit and selective fault or cancellation cleanup |
| S22R39 | Bounded read-only resource service, pointer checks and owner-bound handles |
| S22R40 | Pinned Manifest Viewer pilot and resource interaction |
| S22R41 | Kernel-owned launch policy, explicit grants and lifecycle checks |
| S22R42 | Shared window boundary passed denial and accounting through S22R43R2 |
| S22R43R2 | Tally Counter graphical interaction, isolation and cleanup passed on this ISO |

The separate S22R42R1 Viewer ISO
6dfa1937f16568069977b6829d2457411ae340e8ab6f12afb3a8f2b155938e2f
remains partially qualified. Its interaction evidence covers creation,
movement, exposure, focus, fault and close. Its application-specific
ungranted window requests and complete resource baseline comparison remain
open. Counter evidence does not qualify that Viewer binary.

## New managed runs

| Gate | FXSAVE | XSAVE |
| --- | --- | --- |
| Authenticated CPL3 launch and service authorization | Pass | Pass |
| Ungranted, cross-owner, forged and stale requests | Pass | Pass |
| Window creation, keyboard and mouse routing | Pass | Pass |
| Movement, exposure and focus | Pass | Pass |
| Independent instances, cancellation and fault | Pass | Pass |
| Close, relaunch and bounded cycles | Pass | Pass |
| Resource baseline, legacy interaction and PIT progress | Pass | Pass |

FXSAVE reservation 046d37e5c8b34b0ebdf58bb1b7f675bc and XSAVE reservation
55d70c0241f84367bc50365e7b2c5f5c both exited with code 0 after owned QMP quit.
Each profile recorded 17 accounting snapshots. The zero-owned-resource
baseline had 4096 free frames and zero invalid frees. The disposable data
source remained unchanged. Final QAC census reported zero QEMU processes,
foreign processes, managed sessions, queued requests and blocked requests.

## Hosted and build checks

All 18 hosted checks passed, along with hosted VFS read and mount-table
integrity checks. The final main build and eight focused regressions passed.
The ISO boot image and all 16 FAT entries verified. Default and diagnostic
symbol audits passed. Full logs and receipts are in the delivery.

## Limits

Qualification covers pinned diagnostic applications on one CPU. General
protected Native ELF readiness remains unqualified. Arbitrary third-party
ELF admission, dynamic linking, general TLS, SMP and wholesale production
application migration remain disabled or outside the qualified contract.
