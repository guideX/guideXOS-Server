# RECOVERY6 evidence index

- `sanitizer/rx37-summary.json`: full RX37 ASan/UBSan counts, CLI result, source snapshot, and Regina differential boundary.
- `sanitizer/cli-controls/1966097bc7c046129c13af64a2267ffd/`: original-binary short/long path direct controls and retained sanitizer replay. The ASan runtime directory is recorded in the replay result.
- `sanitizer/rx37-address/` and `sanitizer/rx37-undefined/`: corrected-source sanitizer per-target logs/status JSON and artifact-preservation records. The top-level 196-case `results.json`, raw binary `.bin` stdout/stderr captures, and full make transcripts remain in the isolated `C:\r6` test clone and local working evidence; the committed `rx37-summary.json` records full-suite counts and the differential boundary.
- `sanitizer/cli-controls/`: original unsanitized build logs, runtime replay logs, and hashes are committed. Its local `.exe`, `.obj`, and `.pdb` build artifacts remain in the integration working directory but are excluded from Git; equivalent test binaries remain in the original/isolated replay locations.
- `sanitizer/private-stack-bridge/`: MSVC AddressSanitizer and clang-cl UndefinedBehaviorSanitizer bridge records and logs. The switch assembly is linked but not instrumented.
- `indirect-call-inventory.json` and `indirect_call_inventory.py`: record-level compiler-report reconciliation and reproducible parser.
- `hosted-rx37/`: RX37 focused assertion/CLI summary and copied protected-artifact preservation manifests. The full console transcript was not saved.
- `hosted-d8cd9b065c804081b6bb35583b359c1e/`: hosted admission/private-stack and CLI usage results.
- `bridge/`: recovery3 shell/VFS bridge regression.
- `stack-audit/` and `stack-audit-result.json`: current RECOVERY6 `.su` reports and selected frame summary. The generated `.ci` graphs remain in the working evidence; the committed source-site inventory is reproducible from the preserved RECOVERY5 reports.
- `freestanding-amd64-result.json` and `default-off-isolation.json`: exact opt-in/default-off commands, linked artifact hashes, object/report counts, and dry-run result. Full make transcripts remain locally and are excluded from Git because they repeat the complete kernel link command on each output line.
- `rx37-clone-record-*.json` and `rx37-clone-guard-*.json`: disposable source clone and protected-root artifact manifest.

No QAC, QEMU, guest boot, release ISO, Mainline merge, or production shell enablement evidence is claimed.
