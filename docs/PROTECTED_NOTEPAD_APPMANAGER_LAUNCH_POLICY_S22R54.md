# S22R54 protected Notepad AppManager launch policy

## Qualification entry

The diagnostic qualification build adds one user-visible Start menu item:
`Protected Notepad (QA)`. It is present only when the bare-metal build enables
`GXOS_S22R51_NOTEPAD_QUALIFICATION`. The existing `Notepad` item remains the
normal production application entry.

Selecting the qualification item dispatches through
`desktop::launch_app` to `AppManager::launchQualifiedProtectedNotepad`. The
AppManager boundary accepts only the exact entry string and exact application
identity `com.guidexos.notepad`, then asks the existing Native ELF manager to
launch that identity. It does not pass the desktop caller's capabilities or
privilege state to the new task.

## Authentication and grants

The Native ELF launch policy authenticates the pinned image and manifest by
application identity, digest, declared capabilities, and resource limits. The
Notepad manifest explicitly declares:

- `WindowAccess`
- `DocumentRead`
- `DocumentWrite`

The kernel grants only the intersection of declared and policy-allowed
capabilities. An unknown identity, mismatched manifest or digest, missing
policy entry, or unauthorized declaration fails the launch. The new AppManager
entry cannot add capabilities to that policy.

Each accepted launch creates a separate protected task with its own identity,
generation, mappings, handles, window ownership, and document state. Normal
exit, cancellation, and fault paths retire resources through the protected
task cleanup path. No resource ownership is inherited from the desktop
process.

## Transition behavior

The existing production route remains available through the built-in
AppModel Notepad (`gxos.builtin.notepad`). The ordinary `Notepad` menu item,
`.txt` default handler, and existing desktop launch path continue to target
that built-in application. The new item is a deliberate qualification-only
choice and is not present in the default-off build. This phase does not change
the default Notepad route.

Diagnostics and fault-injection shortcuts remain compiled out of the default
build. The qualification item is intended for the managed diagnostic ISO only.

## Document contract

The existing protected Notepad contract is retained: ASCII printable bytes
and LF, a 4 KiB maximum, exact logical path `/Documents/NOTE.TXT`, and the
existing document encoding and service behavior. The app cannot choose an
arbitrary document path. Clean-shutdown persistence is reported separately
from crash durability in the S22R54 qualification report.
