# S22R42R1 protected window runtime

## Scope

This change adds a bounded protected window service, value-only input queues, compositor adapters and process cleanup. The diagnostic desktop shortcut F11 launches the authenticated graphical Manifest Viewer. Launch twice to exercise two independent instances. The pilot reads the authorized PacMan manifest, displays its summary, changes its background on click, and supports Q to close and F to fault for qualification. The titlebar close requests cancellation.

Default builds keep diagnostics off. The diagnostic build enables the protected execution and window gates. The pilot image is pinned by its manifest and checked by the build script.

## Delivery status

The implementation and hosted checks are complete. Guest acceptance remains pending because QAC paused admission for an unrelated recovery-required reservation. Neither profile booted the final ISO. The outcome is `S22R42R1_PROTECTED_WINDOW_RUNTIME_PARTIAL`.

The source used for both build receipts is `f86a0c53fda027461477f78baeb17bf8d120daeb`. Subsequent documentation and hosted test changes do not alter the built binaries. Artifact hashes and build receipts are included in the external SHA-256 inventory. The diagnostic ISO is `S22R42R1-WINDOWS-NOT-PUBLIC.iso`.

## Verification

Hosted regression results and the outstanding guest gates are recorded in the qualification report. The ABI and ownership rules are in [PROTECTED_WINDOW_ABI_S22R42R1.md](PROTECTED_WINDOW_ABI_S22R42R1.md). The recovery bundle contains the development branch history.

