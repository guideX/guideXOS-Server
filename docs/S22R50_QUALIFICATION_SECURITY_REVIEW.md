# S22R50 qualification and security review

## Admission and isolation

The opt-in Paint profile selects the exact `com.guidexos.paint` identity. The kernel reads the pinned RAMDISK image, hashes the snapshot and checks the image length and SHA-256 against kernel policy before creating a protected task. The pinned ELF is 8,248 bytes with SHA-256 `1ae4c607f5176ed83c631c9bedd6131e29cab949021fa47c6715145d658d1bb1`. The policy grants only WindowAccess, with one window handle, a 512-byte transfer limit and one page each for code, data and stack. The application cannot obtain filesystem resource access through that grant.

The existing protected task machinery creates private mappings and enters CPL3. The ELF contract separates executable code and writable data. Hosted checks cover W^X, supervisor mappings, launch policy and syscall validation. The FXSAVE and XSAVE guests exercised the actual authenticated entry and denial probes. CPU diagnostics reported FXSAVE with XSAVE disabled and XSAVE with XCR0 `0x7`, respectively.

## Window and input

The window service checks the capability and task identity and generation. Tokens are resolved against their owner. Uploads copy bounded user data into kernel staging storage and validate dimensions, stride and length before applying pixels. Polling copies events into validated user buffers. The guest probes denied reduced grants, resource access and an invalid user buffer. A second instance exercised cross-owner denial and separate canvas state.

The pinned application keeps a private canvas, interpolates brush strokes and clips drawing to the 240 by 80 canvas below the toolbar. It supports pen, eraser and clear through keyboard and pointer controls. Guest screenshots checked connected stroke legs, unchanged areas outside the canvas, local erasure, full clear, movement, exposure and focus routing. Reopening produced a blank canvas.

## Lifecycle and accounting

Window retirement unregisters the compositor window and requests a desktop redraw. Task cleanup releases owned windows and protected mappings. Both guests exercised a guard-page fault, title-bar cancellation, normal close and relaunch. Accounting returned to baseline after the last task was reaped. QAC ownership was verified before QMP shutdown, the client exited with code zero, and reservations were released.

## Production and compatibility

Paint selection, F10 launch and added qualification probes are compile-time opt-ins. The default build used only `GXOS_PUBLIC_PREVIEW_SECURITY_PROFILE`. Its kernel and ramdisk hashes match the accepted default build. Existing production Paint and Calculator routes remain in place. Hosted Calculator, Manifest Viewer and window contract checks passed, including the Tally Counter contracts. The guests also exercised legacy Explorer input and PIT progress. VFS read and mount-table tests passed. No scheduler, compositor, taskbar or VFS implementation changes were introduced beyond the reviewed desktop shortcut and protected window changes.

No filesystem saving, arbitrary ELF admission, general dynamic linking, general TLS or SMP was introduced. The review covers the changed code and the recorded tests. Production Paint and Calculator were checked through source and default-build equivalence, without a separate interactive production-app guest run.

## Historical screenshot discrepancy

The original S22R49 FXSAVE keyboard-clear failure did not reproduce on the retained frame. The recorded predicate found zero foreground pixels when replayed. Cursor-shaped differences remained in the old canvas comparison, but the cursor colors do not establish the cause of the original foreground assertion failure. The updated helper parks the cursor outside the window and checks full canvas equality after clear. Both S22R50 profiles passed these checks and the independent screenshot validation.
