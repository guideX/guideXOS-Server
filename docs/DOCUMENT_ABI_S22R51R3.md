# S22R51R3 document ABI and authorization

## Entry and ownership

The protected interrupt gate uses `int 0x80`. RAX selects the operation, RDI carries ABI version 1, RSI carries the open mode or document token, RDX carries the user buffer address, RCX carries its length, and R8 carries the read offset. The signed return value is in RAX. Unused fields must be zero. The maximum transfer is 512 bytes and the document limit is 4096 bytes.

| Operation | Value | Behavior |
| --- | --- | --- |
| Open | 0x1201 | Copies the exact path from user memory and checks requested read/write grants. |
| Read | 0x1202 | Reads from the installed document at the supplied offset. |
| Begin | 0x1203 | Starts an exclusive staged save for the token. |
| Append | 0x1204 | Copies a bounded chunk into kernel-owned staging storage. |
| Commit | 0x1205 | Runs the staged replacement and reports its result. |
| Close | 0x1206 | Releases the token and discards any uncommitted staging data. |

The kernel derives identity, generation and grants from the admitted process. Tokens are scoped to that identity and generation. Stale, forged and cross-process tokens fail. User buffers are copied through the existing protected memory checks. The service permits one document token per Notepad process and serializes writers.

## Path and storage

Only the exact logical spelling `/Documents/NOTE.TXT` is accepted. Traversal, alternate separators, protected paths, aliases and other names are denied. The VFS adapter requires the direct, writable FAT32 Documents mount on the verified user-data device generation. This mount maps the logical document to `/NOTE.TXT` at the root of the disposable data image.

## Save and recovery

The kernel creates `NOTE.NEW` exclusively, writes bounded chunks, checks write lengths, synchronizes and closes the file, and verifies the staged bytes and length. If a target exists, it is renamed to `NOTE.BAK` before the staged file is installed. The installed file is synchronized. The application then reads back and compares the document before marking it saved.

Failures propagate to the caller. An existing temporary or backup file prevents a new save. The implementation attempts to restore the previous target after installation or synchronization failure. If restoration fails, the backup may remain for recovery. A backup removal failure after successful installation can also leave a backup that blocks the next save.

FAT rename and replacement are not atomic. The sequence cannot guarantee recovery across power loss, interruption or a failed rollback. Preserve the image and inspect the target, temporary and backup files before manual recovery. Guest-originated clean shutdown and read-only checks establish the persistence exercised in qualification. Crash durability remains untested.
