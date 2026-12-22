# S22R51 protected Notepad

Status is partial. This change introduces a standalone bounded document editing model and hosted tests. It does not yet provide a protected ELF, a document syscall service, or desktop integration. Production Notepad is unchanged.

The model accepts printable ASCII and LF, up to 4096 bytes. It supports insertion, selection replacement, forward and backward deletion, cursor movement and vertical navigation. Each instance owns its text. Tabs, CRLF, Unicode, undo and clipboard integration are unsupported. The saved flag is an in-memory state only.

No filesystem access or durability is implemented or qualified. No production routes or diagnostics are enabled.
