# S22R54 Protected Notepad AppManager Launch Policy

## Qualification entry

The diagnostic qualification build adds the Start menu item
`Protected Notepad (QA)`. The ordinary `Notepad` item stays on the built-in
AppModel route. The new entry is compiled only when
`GXOS_S22R51_NOTEPAD_QUALIFICATION` is enabled; the default-off build does not
show it.

The Start menu sends its selected label through the shared
`try_launch_kernel_app()` dispatch. That helper recognizes only the exact
qualification label and calls
`AppManager::launchQualifiedProtectedNotepad()` with the pinned identity
`com.guidexos.notepad`. The AppManager method checks initialization and the
exact entry/identity pair, then invokes the existing authenticated Native ELF
launch policy. Other labels continue through their existing launch resolver.

## Authentication and capabilities

The protected image and manifest are authenticated by exact application
identity, image digest, declared capabilities, and resource limits. The
Notepad manifest declares:

- `WindowAccess`
- `DocumentRead`
- `DocumentWrite`

Native ELF grants only the intersection of declared and policy-allowed
capabilities. Unknown identities, a mismatched entry or manifest, a digest
mismatch, an unknown capability, or missing policy grants fail closed. The
AppManager menu entry cannot add a capability.

The desktop caller does not pass its capabilities or privilege state into the
new task. Each successful launch creates an independently owned protected
task with separate identity, generation, mappings, handles, window, and
document state. Fault, cancellation, and normal exit cleanup retire task
resources through the protected lifecycle path.

## Transition behavior

The production default remains the built-in AppModel Notepad
(`gxos.builtin.notepad`). The ordinary `Notepad` menu item and `.txt` default
handler continue to target it. In the diagnostic ISO, **Start → All Programs
→ Protected Notepad (QA)** is an explicit qualification choice. No existing
Notepad launch is silently redirected, and this phase does not remove the old
route or switch the default.

Diagnostics and fault-injection shortcuts stay disabled in the default
build. The qualification entry is intended for the managed diagnostic ISO.

## Document contract

The existing contract is unchanged: printable ASCII bytes and LF, a 4 KiB
maximum, exact logical path `/Documents/NOTE.TXT`, and the existing document
encoding and service behavior. The protected app cannot select an arbitrary
path. The clean-shutdown persistence result and untested crash-durability
boundary are recorded in the
[S22R54 qualification report](QUALIFICATION_S22R54_PROTECTED_NOTEPAD_APPMANAGER.md).
