# S22R42R2 protected window guest qualification

Outcome `S22R42R2_PROTECTED_WINDOW_RUNTIME_BLOCKED`.

Both managed acceptance requests stopped at QAC admission. No guest booted and no runtime implementation was changed. All guest gates remain open. S22R43 has not started.

## Candidate

The final diagnostic ISO is a byte-for-byte copy of the R42R1 candidate built from `f86a0c53fda027461477f78baeb17bf8d120daeb`. Its SHA-256 is `6dfa1937f16568069977b6829d2457411ae340e8ab6f12afb3a8f2b155938e2f`. The diagnostic flags were `GXOS_PUBLIC_PREVIEW_SECURITY_PROFILE`, `GXOS_S22R36_DIAGNOSTIC_BUILD`, `GXOS_S22R38_DIAGNOSTIC_BUILD`, `GXOS_S22R40_MANIFEST_VIEWER`, and `GXOS_ENABLE_S22R42_PROTECTED_WINDOWS`. The pinned pilot SHA-256 is `5523c8dfed4d31b439fb2f8aa575febca13d3a1ad3a8142e2ee9ef042172e5a6`.

The R42R1 branch at `aa4ffdc3f416a38bc3bc4e48d0f34200298bf4cb` and its complete recovery bundle were verified. All 79 inventory entries matched their sizes and hashes. The only changes after the ISO source were three documentation files and `tests/protected_window_runtime_test.cpp`. The latter is a hosted test and is not a build input for the kernel, loader, or pilot. The original ISO was retained and independently verified with `tools/release_iso.py`.

## Delivery

The branch contains qualification reports and per-profile admission evidence. The external delivery is `D:/CodexArtifacts/S22R42R2/delivery`, including the ISO, build receipts, verification report, recovery bundle and SHA-256 inventory. The qualification report records the admission blocker and pending gates. The default-off build and hosted regression results are recorded there.
