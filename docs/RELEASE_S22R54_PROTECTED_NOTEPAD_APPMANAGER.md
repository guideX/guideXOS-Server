# S22R54 Protected Notepad AppManager Launch

## Release outcome

**S22R54_PROTECTED_NOTEPAD_APPMANAGER_ACCEPTED** for the qualification scope.

The exact diagnostic qualification ISO passed managed FXSAVE and XSAVE guest
qualification, including AppManager launch, authorization, task cleanup,
document editing, and clean-shutdown persistence. This qualification does not
change the production default route.

## Launch and transition policy

The production default remains the built-in AppModel Notepad. The ordinary
**Notepad** menu entry and `.txt` default handler continue to use that route.
In the diagnostic qualification ISO, select **Start → All Programs →
Protected Notepad (QA)** to launch the protected application through
AppManager. The menu keeps both entries visible so the route choice is
deliberate. The default-off build does not expose the qualification entry.

AppManager accepts only the exact entry `Protected Notepad (QA)` and exact
identity `com.guidexos.notepad`. The authenticated image and manifest grant
`WindowAccess`, `DocumentRead`, and `DocumentWrite`; Native ELF policy grants
only the declared and allowed intersection. Each accepted launch owns an
independent protected task and resources. The desktop caller's privilege
state is not inherited by the new task.

The launch policy and transition are documented in
[PROTECTED_NOTEPAD_APPMANAGER_LAUNCH_POLICY_S22R54.md](PROTECTED_NOTEPAD_APPMANAGER_LAUNCH_POLICY_S22R54.md).

## Build identity

Both final builds came from source commit
`b8d6e0472902fb973bff9374a188d76af6b65667`; both receipts record a clean source
worktree at build start and a passed symbol audit.

| Build | Build ID | Profile flags | Kernel bytes | Kernel SHA-256 | Loader SHA-256 |
| --- | --- | --- | ---: | --- | --- |
| Default-off | `c489aa91-e572-4dc8-a3f3-cfe7edb8e559` | `GXOS_PUBLIC_PREVIEW_SECURITY_PROFILE` | 2,857,896 | `4c2f667a281aa44ed8467e281696254309ca72005b4e47b1c803c0dc50e61c63` | `a7a8667b2acf40c0dc382d2fca351d0eeffba425d3b6af35794e87dc7c5b6f6f` |
| Diagnostic qualification | `7eb39d41-68d8-4f86-9a77-38b50e93bb0b` | Public Preview plus S22R36, S22R38, S22R40, S22R42 and S22R51 qualification flags | 3,080,824 | `18759418c9626591293026f362fff3388a290cc0986bd4d84c6dbeb12601dab2` | `e618090a0b3b04636a777bfc78ed9943726527a0f4bb0e08f78d274ee0301741` |

The protected ELF is 8,789 bytes with SHA-256
`a49a328b406812e5e2fb7f75bb66eaca6bd6cb5e0aac231e769c52069edc6afd` and
identity `com.guidexos.notepad`. Its manifest is pinned to SHA-256
`5d5441e88bf43adf7f94eb7b5b661ed21b89c8b61adfd549bc98e412187d4be8`.

## Qualification ISO

The final bootable UEFI qualification ISO is
`S22R54-PROTECTED-NOTEPAD-APPMANAGER-QUALIFICATION.iso`, 134,285,312 bytes,
SHA-256 `991b7a7384000d7b5036354d72748607863d02ee751c3f151ba0bca46e00598f`.
Its 128 MiB FAT boot image has SHA-256
`a0d99b282818c25011c4bf4ce855d6d72f3376e4b288d89100daa394fa066f5e`; ISO
verification records UEFI platform `0xEF`, no-emulation boot, and a valid boot
catalog. The package inventory and build provenance are in
[`qualification/s22r54/SHA256-INVENTORY.json`](qualification/s22r54/SHA256-INVENTORY.json)
and [`qualification/s22r54/build-provenance.json`](qualification/s22r54/build-provenance.json).

The hosted regression results, managed guest ownership, FXSAVE/XSAVE evidence,
and QAC cleanup census are in the
[S22R54 qualification report](QUALIFICATION_S22R54_PROTECTED_NOTEPAD_APPMANAGER.md).

## Claim boundary

Clean-shutdown persistence across separate guest boots was verified under
both FXSAVE and XSAVE. Crash or power-loss durability was not tested. The
4 KiB ASCII document contract and existing encoding behavior were retained.
Only the individually pinned protected Notepad launch was qualified; general
Native ELF readiness, other identities, dynamic linking, SMP behavior, and
unrestricted filesystem access remain outside this result.
