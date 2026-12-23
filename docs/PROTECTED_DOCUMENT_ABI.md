# Protected document ABI and authorization

The opt-in interrupt gate accepts version 1 in RDI, a mode or owned token in RSI, a user address in RDX, length in RCX and read offset in R8. Operations 0x1201–0x1206 open, read, begin, append, commit and close. Unused buffer fields and offsets must be zero. Transfers are bounded to 512 bytes and documents to 4096 bytes.

The kernel derives identity and generation from the current task and checks the admitted application identity and explicit read/write grants. Handles belong to that task generation. User copies use validated task mappings. Only the exact canonical /Documents/NOTE.TXT spelling is accepted. Traversal, alternate separators, aliases and other paths are denied. The VFS backend requires the direct writable FAT Documents mount.

Commit stages NOTE.NEW, synchronizes and verifies its bytes, moves the previous file to NOTE.BAK, installs the staged file and synchronizes the installed file. Failure attempts restoration. Existing sidecars cause denial. Rename and rollback do not provide atomic replacement or power-loss durability. Saved status must follow a successful commit.
