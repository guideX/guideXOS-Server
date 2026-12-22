# S22R49 protected application qualification

Outcome `S22R49_PROTECTED_APPLICATION_MIGRATION_PARTIAL`.

The compiled source commit is `be2161b6e297e6915e15b8e06869a4ddbe1288cc`. Both builds report clean source. The default kernel has only the Public Preview security profile. The diagnostic ISO SHA-256 is `81d767339e7e59fa5ac7d0ad54423f3ae8b2a0c7f52a57a5a5ae6ad322489593`. The pinned Paint ELF SHA-256 is `1ae4c607f5176ed83c631c9bedd6131e29cab949021fa47c6715145d658d1bb1`. The boot image, 16 FAT files and embedded ELF were verified.

All 20 hosted checks passed, including the Paint ELF window model and earlier protected application regressions. The model covers drawing, interpolation, erasing, clearing, boundaries, grant denial, ownership, allocation failure and cleanup.

## Managed guests

- FXSAVE — {"failure": "Keyboard clear failed", "gates": {"desktopLaunch": true, "mouseDrawing": true}, "outcome": "INCOMPLETE", "pass": false, "qacExitCode": 0, "released": true, "reservation": "96df098710b042f8a2ca6409312e3f3c", "sourceDataUnchanged": true}
- XSAVE — {"failure": "No completed guest summary", "pass": false}

Detailed summaries, serial excerpts and captured screenshots are in `docs/evidence/s22r49`. Full serial and QMP logs and original screenshots are in the external delivery. The earlier FXSAVE attempts were incomplete and are retained in the artifact directory.
