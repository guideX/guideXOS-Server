# S22R51R3 protected Notepad release

Outcome `S22R51R3_PROTECTED_NOTEPAD_PARTIAL`. Functional gates passed. QAC marked the registered child degraded, leaving exclusive-execution attestation open.

The opt-in protected Notepad runs an authenticated freestanding ELF at CPL3. The desktop launches it with F9 in the diagnostic build. F8 requests a diagnostic guard-page fault in the focused protected window. The production build leaves these diagnostics disabled and preserves the existing application routes.

## Runtime

The editor supports up to 4096 ASCII bytes, including line feeds. It provides multiline insertion and deletion, cursor movement, shift-key and mouse-drag selection, cursor-following scrolling, and bounded redraw. New, Open and Save are available from the toolbar and Ctrl+N, Ctrl+O and Ctrl+S. Each instance has separate private document and readback pages.

The kernel admits only the pinned `com.guidexos.notepad` image and grants window access and document read/write. The document service permits the exact logical path `/Documents/NOTE.TXT` on the trusted writable user-data mount. The application cannot select arbitrary paths or load arbitrary ELF images.

The save path stages and synchronizes a temporary file, verifies its bytes, moves any prior document to a backup, installs the staged file and synchronizes the installed file. The application reads back the result before displaying SAVED. See [document ABI and authorization](DOCUMENT_ABI_S22R51R3.md) for failure and recovery limits.

## Build and artifacts

The qualified code build used commit `232dbc562ef795f141513e5506dcecb2ce6f5ad3` from clean detached worktrees. Both the production kernel and loader and the diagnostic kernel and loader completed. The pinned Mbed TLS profile was verified in each checkout.

The diagnostic ELF is 8789 bytes and has SHA-256 `a49a328b406812e5e2fb7f75bb66eaca6bd6cb5e0aac231e769c52069edc6afd`. The diagnostic ISO SHA-256 is `a81e84fa9696cf5911b2fc57cb553483de5453687001b7e2f70dccf7c71f07a5`. The [qualification report](QUALIFICATION_S22R51R3_PROTECTED_NOTEPAD.md) records the build inventory and guest evidence.

## Scope

The production image has diagnostics off. No general ELF loading, dynamic linking, thread-local storage, SMP or unrestricted filesystem access is enabled. Clean-shutdown persistence is qualified separately from crash durability. FAT replacement remains non-atomic and recovery may require a retained backup.
