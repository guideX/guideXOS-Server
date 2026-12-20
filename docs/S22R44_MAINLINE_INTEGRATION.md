# S22R44 mainline integration

Outcome S22R44_INTEGRATION_QUALIFIED_LOCAL_ONLY

## Integration

Local main fast-forwarded from 798ba6aa64aa510e293937c2088c6495864942e4 to
76609b19cb5e89dc07e6ad0dc6c23196e787051e. The isolated candidate on
codex/s22r44-integration had the same commit. The 47-commit development
history remains intact. No merge conflicts or executable source changes
were required. PHYSICAL1, historical branches, existing worktrees and
accepted artifacts were retained.

The S22R43R2 delivery inventory verified all 105 entries and its recovery
bundle verified as complete history. Git connectivity passed. The GitHub
API reported main at the original base before integration and after the
SSH push attempt. The ordinary SSH push failed with exit 128 and
Permission denied (publickey). No credentials or remote URLs were changed.

## Review

The fixed ELF parser admits two bounded load segments at pinned addresses.
The source reader checks the read-only release RAMDISK identity and SHA-256
before mapping. Private code, data and stack frames derive RX or RW/NX
permissions from their ownership. The guard stays unmapped and inherited
kernel mappings remain supervisor-only. Mapping failure releases pending
frames and destroys the partial address space.

The task scheduler validates CR3, task generation, the kernel entry stack
and TSS RSP0 around protected transitions. FXSAVE and XSAVE state belongs
to the task. Syscalls derive the caller and grants from kernel records,
validate user mappings page by page and enforce handle ownership. Cleanup
retires the matching task resources and windows off the user stack.

The protected window adapter owns its pixels, event queue and compositor
registration. Window tokens bind to identity and generation. Focus changes
clear queued events, and input follows the desktop routing. Clipping
bounds presentation to the client and screen. The pinned Viewer and Counter
use separate diagnostic profiles. The shared boundary passed the new
Counter guest checks. The separate Viewer ISO retains its partial status.

The default build has only the Public Preview security profile enabled.
The diagnostic mapper, window tick and diagnostic heap accounting symbols
are absent from the default kernel. Production PacMan and VFS paths remain
in place. The default kernel hash matches the prior accepted default
kernel. Historical evidence retains its original line endings and whitespace.

## Verification

The candidate default kernel and loader, diagnostic kernel, pinned Counter
fixture and diagnostic ISO built successfully from clean source. Both guest
profiles ran on the new ISO with SHA-256
6a21a4aa5b14d788c37c76ca16a754081a14a1d066a35aa070c03f8866dba72b.
The final default-off build on local main and eight focused regressions
passed. See S22R44_QUALIFICATION.md for scope and evidence.

The external delivery is D:/CodexArtifacts/S22R44/delivery. It contains
the source inventory, artifact hashes, build receipts, hosted results,
guest logs and screenshots, QAC census and complete-history recovery bundle.
The final documentation commit follows the qualified executable source
and changes documentation and evidence only.
