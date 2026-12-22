# S22R50 protected Paint mainline integration

## Outcome

`S22R50_PAINT_INTEGRATED_LOCAL_ONLY`

The accepted S22R49R1 commit `e26913c8655c2518fc08ac1b813ca9aea8877b39` descends from the previous local main `b3e206a8e157a9e783d40d1353ad6a30caa9cbab`. The isolated candidate was advanced by fast-forward. No unrelated feature branches were merged. The accepted commits and prior worktrees remain intact.

## Qualification

All 109 accepted delivery inventory entries matched their sizes and SHA-256 hashes. The complete-history S22R49R1 bundle verified, its accepted ref matched, and the retained verification repository passed `git fsck`.

The candidate built the default-off kernel and loader, pinned Paint ELF and diagnostic ISO from clean source at the accepted commit. All 20 hosted checks passed, including processor state, launch policy, window and syscall contracts, and application fixtures. Additional VFS read and mount-table checks passed 4/4 and 19/19. The new ISO boot image and all 16 FAT files verified. The embedded ELF matches the pinned identity.

Both rebuilt kernels and ramdisks match the accepted hashes. The rebuilt EFI loaders differ from the accepted loaders. The newly packaged ISO was therefore qualified under FXSAVE and XSAVE. Its SHA-256 is `e539510fa3c9eb81d96c6c35b3ebc9773a863f0ba8f234aba0fb231ea848b77a`. Both runs passed the full scenario suite, including F10 launch, CPL3 admission, drawing, erase and clear, keyboard and mouse, clipping, movement and exposure, independent instances, denials, fault and cancellation cleanup, close and relaunch, accounting and PIT progress. Each owned QMP session closed with exit code zero and released its reservation. The source data image remained unchanged. Final QAC status showed zero sessions, reservations and QEMU processes.

## Launch routes

Production retains the existing desktop Paint and Calculator routes and Public Preview policy. Diagnostics remain off by default. The production kernel hash matches the accepted default-off kernel. The opt-in diagnostic profile launches the pinned protected Paint ELF with F10. P selects the pen, E selects the eraser, C clears, Q closes, and F triggers the qualification fault. No save route was added.

## Screenshot evidence

The historical S22R49 clear failure was not reproduced by replaying its predicate on the saved frame. The exact cause remains unknown. Cursor-shaped differences affected whole-canvas comparisons. The updated harness moves the cursor outside the window and compares the canvas with its initial image. Both profiles passed the updated pixel checks. Selected PNGs and the independent validation results are in `docs/evidence/s22r50`.

## Git and artifacts

SSH authentication to GitHub returned `Permission denied (publickey)` with exit code 128. Live remote main and its ancestry could not be verified, so no push was made. No credentials or remote URLs were changed. The integrated local main and its complete-history recovery bundle are recorded in `D:\CodexArtifacts\S22R50`. That directory contains the ISO, build receipts, full guest logs, screenshots, QAC cleanup logs, SHA-256 inventory and bundle verification. Final Git identity and verification results are recorded in its delivery evidence.
