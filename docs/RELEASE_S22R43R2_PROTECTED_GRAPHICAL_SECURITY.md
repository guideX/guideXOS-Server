# S22R43R2 protected graphical security

Outcome `S22R43R2_PROTECTED_GRAPHICAL_SECURITY_ACCEPTED`.

The starting commit was `ea3388b0168fa5090e4f030f6466603650e5f509`. The isolated branch is `codex/s22r43r2`. Main remains at `798ba6aa64aa510e293937c2088c6495864942e4`.

The S22R43R1 delivery inventory and complete recovery bundle verified. Its tally ISO was `4f1a74b6c573e2b2172ce6dde633e2fb11ccdd2bfe446d3d9bfea85969b2cab1` and its separate viewer candidate was `6dfa1937f16568069977b6829d2457411ae340e8ab6f12afb3a8f2b155938e2f`. Both had partial grant and accounting evidence.

## Final build

The clean build source was `037ee9fcd9bbe91e456438538dde8b646fb6417e`. Later commits contain verification, evidence and documentation. Both builds used AMD64 and ServerV03PublicPreviewPacManOnly. The default kernel used only `GXOS_PUBLIC_PREVIEW_SECURITY_PROFILE`. The diagnostic build additionally enabled S22R36, S22R38, S22R40, S22R42, S22R43 and `GXOS_ENABLE_S22R43R2_SECURITY_DIAGNOSTIC`. Full flags and toolchain identities are in the build receipts.

The final `S22R43R2-SECURITY-NOT-PUBLIC.iso` SHA-256 is
`fee11bf39ef25ed51d26b4a503e27f3d5bb9a590fea26487d6be6758af5fb63d`.
The embedded authenticated fixture SHA-256 is
`014a2994d227c83792a42edfa9a3c859cbf08a1d2f7c0f6c0bde250931d69792`.
The ISO boot image, all 16 FAT entries, the nested fixture and both kernel and loader receipts verified.

## Acceptance

Both processor profiles passed on that exact ISO. See [resource qualification](QUALIFICATION_S22R43R2_RESOURCE_ACCOUNTING.md) and [S22R42 status](QUALIFICATION_S22R42_S22R43R2_UPDATE.md). All 18 hosted checks passed. No arbitrary ELF admission, dynamic linking, general TLS or SMP was enabled. The diagnostic control and heap checks default off.

The delivery contains the ISO, build receipts, per-profile logs and screenshots, SHA-256 inventory and a complete recovery bundle. Writable guest data copies are excluded. No S22R44 work was started.
