# S22R54 protected Notepad AppManager launch

## Release scope

S22R54 adds a qualification-only AppManager entry for the individually
authenticated protected Notepad. In the diagnostic build, select
**Start → All Programs → Protected Notepad (QA)**. The entry dispatches through
AppManager with the exact identity `com.guidexos.notepad` and relies on the
existing authenticated image, manifest, capability, and per-task ownership
checks.

The default-off build keeps the production Notepad route. The ordinary
`Notepad` item and `.txt` default handler continue to use the built-in AppModel
Notepad. S22R54 does not change the default route.

The launch policy and transition details are in
[Protected Notepad AppManager launch policy](PROTECTED_NOTEPAD_APPMANAGER_LAUNCH_POLICY_S22R54.md).

## Build identity

Source commit: `4ecca19fb699df9cb69826d3ba5dccee9ed088ef`.

| Build | Build ID | Protected Notepad flags | Kernel bytes | Kernel SHA-256 |
| --- | --- | --- | ---: | --- |
| Default-off | `2ea24922-b7ed-42b6-b969-38b3cb838c76` | absent | 2,857,896 | `4c2f667a281aa44ed8467e281696254309ca72005b4e47b1c803c0dc50e61c63` |
| Diagnostic qualification | `0fb7951f-dc93-4c59-8617-c647c829de6e` | `GXOS_S22R51_NOTEPAD`, `GXOS_S22R51_NOTEPAD_QUALIFICATION` | 3,080,824 | `c1fe1531f066364aff62c4243205f508429391f2d077b053a9a51369ffaefa49` |

Both build receipts record a clean source worktree and successful symbol
audit. The default bootloader is 58,368 bytes with SHA-256
`09e4f5cfc7022a83dd376fe7461067cc2d307360fd429376c077113c339b78e2`. The
diagnostic bootloader is 58,368 bytes with SHA-256
`b540d05f5f158e9e6bf07a0a2c6bbb0963ab4b5e71908a8aa7ab8c05349df8e1`.

The protected ELF was rebuilt from `tests/fixtures/s22r51` with the pinned
manifest. The result is 8,789 bytes, SHA-256
`a49a328b406812e5e2fb7f75bb66eaca6bd6cb5e0aac231e769c52069edc6afd`, identity
`com.guidexos.notepad`. Its declared capabilities remain WindowAccess,
DocumentRead, and DocumentWrite.

## Qualification ISO

The bootable UEFI qualification ISO is
`S22R54-PROTECTED-NOTEPAD-APPMANAGER-QUALIFICATION.iso`, 134,285,312 bytes,
SHA-256 `221d53b624e5c81435f89eb6ba1674bf7cf131db746bd82757a60bb579863832`.
Its 128 MiB FAT32 boot image has SHA-256
`f3e1b7d042c6ab5ddd59d6d258114ba1abc645e8f2e5066c8e7d98a6b91104b3` and
contains the diagnostic kernel, loader, and pinned Notepad ELF. Build
provenance and the per-file SHA-256 inventory are in
`D:\CodexArtifacts\S22R54\package-final-rebuilt`.

Hosted regression results, managed FXSAVE/XSAVE evidence, QAC ownership and
cleanup records, and the final qualification outcome are in
[QUALIFICATION_S22R54_PROTECTED_NOTEPAD_APPMANAGER.md](QUALIFICATION_S22R54_PROTECTED_NOTEPAD_APPMANAGER.md).

## Claim boundary

The production default remains built-in Notepad. Protected Notepad is exposed
only through the explicitly named qualification menu item in the diagnostic
ISO. Persistence claims, crash-durability status, and broader Native ELF
qualification limits are recorded with the guest evidence in the companion
qualification report.
