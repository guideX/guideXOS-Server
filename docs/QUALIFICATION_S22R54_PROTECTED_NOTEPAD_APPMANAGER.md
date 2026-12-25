# S22R54 Protected Notepad AppManager Qualification

## Outcome

**S22R54_PROTECTED_NOTEPAD_APPMANAGER_ACCEPTED**

The exact final diagnostic ISO passed managed guest qualification under both
FXSAVE and XSAVE. The AppManager launch, authenticated identity and grants,
protected document access, independent instances, fault and cancellation
cleanup, normal close and relaunch, and clean-shutdown persistence checks
passed. The default Notepad route was not changed.

## Preflight and provenance

- S22R53 recorded local and live GitHub `main` at
  `1c0300b8423ff79c167d30ffa35c0a71c97da8dd`. At S22R54 preflight, live
  GitHub `main` was still at that SHA, while the workspace's local `main`
  pointer was `78c798cf56134fee668e05088f99423b30237305`, a descendant carrying
  taskbar-integration work. That local branch was left untouched. The isolated
  `codex/s22r54` branch was created from the exact S22R53 commit, preserving
  the requested S22R53 source baseline.
- The S22R52 delivery inventory was rechecked: 143 entries, zero missing or
  mismatched files. The S22R52 recovery bundle passed `git bundle verify` and
  contains complete history through the synchronized `main` tip.
- The S22R53 regression report and S22R52 baseline qualification records were
  reviewed. S22R53 did not add a separate recovery bundle or artifact
  inventory; it points to the verified S22R52 bundle and 143-entry inventory.
- The source for both S22R54 builds is
  `b8d6e0472902fb973bff9374a188d76af6b65667`. Both build receipts record a
  clean source worktree at build start and a passed symbol audit.

The S22R54 diagnostic ISO is 134,285,312 bytes, SHA-256
`991b7a7384000d7b5036354d72748607863d02ee751c3f151ba0bca46e00598f`. It is a
bootable UEFI ISO with platform ID `0xEF`. Its 128 MiB FAT boot image SHA-256
is `a0d99b282818c25011c4bf4ce855d6d72f3376e4b288d89100daa394fa066f5e`.
`qualification/s22r54/SHA256-INVENTORY.json` records the ISO and packaged
components. `qualification/s22r54/build-provenance.json` records build IDs,
flags, hashes, and source identity.

The ISO file is preserved at
`D:\CodexArtifacts\S22R54\package-final-routed-v2\S22R54-PROTECTED-NOTEPAD-APPMANAGER-QUALIFICATION.iso`.

| Artifact | Build ID | Bytes | SHA-256 |
| --- | --- | ---: | --- |
| Default-off kernel | `c489aa91-e572-4dc8-a3f3-cfe7edb8e559` | 2,857,896 | `4c2f667a281aa44ed8467e281696254309ca72005b4e47b1c803c0dc50e61c63` |
| Default-off loader | same build | 58,368 | `a7a8667b2acf40c0dc382d2fca351d0eeffba425d3b6af35794e87dc7c5b6f6f` |
| Diagnostic kernel | `7eb39d41-68d8-4f86-9a77-38b50e93bb0b` | 3,080,824 | `18759418c9626591293026f362fff3388a290cc0986bd4d84c6dbeb12601dab2` |
| Diagnostic loader | same build | 58,368 | `e618090a0b3b04636a777bfc78ed9943726527a0f4bb0e08f78d274ee0301741` |
| Protected Notepad ELF | pinned fixture | 8,789 | `a49a328b406812e5e2fb7f75bb66eaca6bd6cb5e0aac231e769c52069edc6afd` |
| Final diagnostic ISO | — | 134,285,312 | `991b7a7384000d7b5036354d72748607863d02ee751c3f151ba0bca46e00598f` |

## Launch policy and route

The production default remains the built-in AppModel Notepad. The ordinary
`Notepad` entry and `.txt` default handler retain that route. In the
diagnostic ISO, the user deliberately selects **Start → All Programs →
Protected Notepad (QA)**. The captured menu shows both the production
`Notepad` entry and the qualification entry.

The Start menu dispatch routes only the exact qualification label through
`AppManager::launchQualifiedProtectedNotepad()`. AppManager requires entry
`Protected Notepad (QA)` and exact identity `com.guidexos.notepad`. The
authenticated ELF and manifest grant `WindowAccess`, `DocumentRead`, and
`DocumentWrite`; the Native ELF policy grants only the declared and allowed
intersection. The desktop process does not pass its privilege or grants into
the protected task. Each launch has independent protected task ownership and
cleanup.

The exact document path `/Documents/NOTE.TXT`, 4 KiB maximum, printable ASCII
and LF contract, and existing encoding behavior were retained.

![Diagnostic menu showing the production and qualification Notepad entries](qualification/s22r54/guest/screenshots/fxsave-A-protected-and-production-menu.png)

## Hosted regressions

The final source passed all 16 hosted S22R37–S22R53 regression runners. The
four protected Notepad model, dispatch, document-service, and reap contracts
also passed. The S22R54 AppManager launch policy test passed. The policy and
Native ELF suites reject altered labels or identity, manifest and digest
mismatches, unknown capabilities, and missing or denied grants.

The machine-readable results and per-test logs are in
`qualification/s22r54/hosted-results.json` and `qualification/s22r54/hosted/`.

## Managed FXSAVE and XSAVE evidence

Every run below used the exact final ISO SHA-256 listed above. For each
profile, phase B started from the exact user-data image hash produced by phase
A after its clean guest shutdown. Phase B reopened the saved document, then
edited and saved it again.

| Profile / phase | Result | Protected launches | QAC reservation | QAC owner | QEMU child PID | User-data image SHA-256, before → after |
| --- | --- | ---: | --- | --- | ---: | --- |
| FXSAVE A | PASS | 4 | `81b31217afa842cc9661b6faf1a5f6de` | `LEON2_RDT\guideX` PID 13772 | 32300 | `72d7a69c17840e30a7526dc288a51731207104af98abfc2e16e46ad7d48e8c33` → `9d66107e5f3dadee85da2a6909362869b468b9bb6772bc9ad1ad3053d8f5e3af` |
| FXSAVE B | PASS | 1 | `febddfd75912449484a250ebe80a8a57` | `LEON2_RDT\guideX` PID 25900 | 21148 | `9d66107e5f3dadee85da2a6909362869b468b9bb6772bc9ad1ad3053d8f5e3af` → `39d7f0d3442aa97c8b545cc1c991d5cc9e583ec0a4d035b13b2060afe9f1aa10` |
| XSAVE A | PASS | 4 | `18140c2b399e403691363778cc85bb4d` | `LEON2_RDT\guideX` PID 28152 | 1596 | `be878d9c907329dd9f8ba21143e35dac20f5f5bd074c269136e47d2678c1ddd4` → `04cad8939dc41abe46aef8091c76401f026c135e30f15e4a59fb1854a7e8559f` |
| XSAVE B | PASS | 1 | `0cf5ee8211694497ae65e35621dad5a5` | `LEON2_RDT\guideX` PID 31796 | 31660 | `04cad8939dc41abe46aef8091c76401f026c135e30f15e4a59fb1854a7e8559f` → `9441e696f517884e08b0a45404dbc468dfeee35d9f67b2ebe634607e6d23b4ca` |

All four exact-ISO run summaries report AppManager qualification launch,
authenticated protected runtime, CPL3, effective authorization denials,
authorized document workflow, independent instances, fault cleanup, clean
guest shutdown, managed QAC ownership, and QAC cleanup. The FXSAVE and XSAVE
phase A runs launched four protected instances each, faulted one instance,
and relaunched after cleanup. The phase B runs reopened the saved document and
saved additional text. Screenshots show the saved content, and serial logs
show `/Documents/NOTE.TXT` opens and the authorization denials.

The guest diagnostics also recorded cancellation isolation, reaping of the
cancelled task, preservation of a surviving task, and frame-accounting return
to baseline. Protected Notepad fault injection ran at CPL3 and its task,
window, handles, mappings, stack, and owned resources were reaped. Normal
shutdown produced a QEMU guest shutdown event; each QAC-managed child then
exited and its reservation entered `Released` state.

The final serial logs contain repeated PIT heartbeat progress during all four
managed runs (FXSAVE A/B: 84/36 heartbeat records; XSAVE A/B: 96/36). Desktop
input and window interaction completed through the recorded QMP sessions.
Resource-accounting markers returned to baseline after cleanup.

![FXSAVE relaunch and saved document](qualification/s22r54/guest/screenshots/fxsave-B-saved-after-relaunch.png)

![XSAVE relaunch and saved document](qualification/s22r54/guest/screenshots/xsave-B-saved-after-relaunch.png)

Per-run summaries, serial and QMP transcripts, QAC active/final inspections,
and per-run censuses are under `qualification/s22r54/guest/`. Serial and QMP
logs are gzip-compressed. The full QAC reservation ledger is
`qualification/s22r54/QAC-CLEANUP-CENSUS.json`.

## Persistence, readiness, and limits

Clean-shutdown persistence was verified in each profile by matching phase A's
post-shutdown image hash to phase B's pre-boot image hash, then reopening the
document in the separately started guest. This verifies persistence across a
clean shutdown and reboot. Crash, reset-during-write, and power-loss
durability were not tested.

The AppManager route is qualified and ready for a separate reviewed decision
about replacing the current Notepad route. This phase leaves the built-in
AppModel Notepad as the default and keeps the protected entry qualification
only.

The result does not qualify Native ELF as a general application platform.
Only the exact pinned Notepad identity and declared capability set were
tested. Other identities, broader ELF formats and dynamic linking, SMP, and
unrestricted filesystem access remain unqualified.

## QAC cleanup census

The final coordinator census reports zero QEMU processes, zero reservations,
zero managed sessions, and zero queued reservations. All 21 observed S22R54
QAC records were queried after use: one queued reservation was cancelled
before launch and the other 20 reservations were released after managed
child exit. The four qualification reservations above each ended `Released`
with verified ownership. The complete owner, child PID, state, reason, and
time records are preserved in `qualification/s22r54/QAC-CLEANUP-CENSUS.json`.
