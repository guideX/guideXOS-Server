# S22R51R1 protected Notepad

Status is partial. The bounded document authorization, staging and VFS replacement components are present. The production Notepad is unchanged. The authenticated ELF, desktop route, syscall gate and lifecycle integration remain pending.

The service permits only the exact diagnostic document /Documents/NOTE.TXT, with separate kernel-issued read and write grants. Handles are bound to task identity and generation. The ABI uses version 1 operations 0x1201 through 0x1206. Open accepts a mode and a bounded path; read accepts a handle, offset and bounded output buffer. Begin, append, commit and close operate on owned handles. The kernel adapter uses the existing validated user-copy functions. It is not connected to a running task.

Replacement writes and flushes NOTE.NEW, checks its bytes, moves the old file to NOTE.BAK, installs the new file and flushes it. Failure attempts restoration. Existing sidecars cause the operation to fail closed. FAT rename does not overwrite an existing file. Replacement is not atomic and rollback can fail. A backup may remain for recovery. No crash durability is established.
