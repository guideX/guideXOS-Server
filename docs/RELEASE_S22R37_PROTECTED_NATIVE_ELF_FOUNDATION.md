# S22R37 protected Native ELF foundation

Starting commit 798ba6aa64aa510e293937c2088c6495864942e4, tree e9a74bed7e037d9c8fdc9624fcf882f79ef21023. Live SSH main verified.

## Design

The existing task address space owns its root, private page tables and frames. Its user window has one RX code page at 0x7f8000000000, one RW/NX data page at +0x1000, an unmapped guard at +0x2000 and one RW/NX stack page at +0x3000. The first ELF must fit these two image pages. The existing mapper derives permissions from frame ownership. Keep the diagnostic layout and kernel supervisor mappings unchanged.

Accept fixed-address little-endian AMD64 ET_EXEC with bounded PT_LOAD segments, no dynamic linking, TLS or relocation processing. Validate the complete plan before allocating frames. Copy authenticated file bytes through owned physical frame pointers and zero BSS. Verify actual mappings before registering the existing protected task. Roll back through the address-space owner and release unmapped frames on failure. Use the existing generation, RSP0, processor-state and off-stack retirement contracts.

The independent application uses a register-only entry contract. RIP is e_entry, RSP is stack top minus 16, aligned to 16 bytes. There is no caller or return address. General registers are unspecified on entry. The application owns no FS/GS bases and uses no red zone. Interrupt entry preserves the established user state. The user code uses its own assembly convention with no kernel calls or Microsoft x64 shadow space. int 0x80 uses RAX for the operation and RDI, RSI, RDX, RCX for version, object, buffer and length. RAX returns a signed result. EXIT is operation 1. Resource operations retain S22R36 semantics.

Executable authorization must pin the exact file bytes and read-only RAMDISK source separately from the PacMan package. No public discovery or callback table is provided. Normal Public Preview stays default-off.
## Implementation and verification status

Outcome `S22R37_ELF_FOUNDATION_ADVANCED`. This is a fixed diagnostic foundation. The ELF has not entered CPL3. No launch service or guest acceptance is enabled.

The NASM source is assembled as ELF64 and linked by LLVM LLD using layout.ld. LLVM objcopy removes the section table from the resulting ET_EXEC, leaving two PT_LOAD headers. The independent linker output was verified byte-identical to the initial fixture. The build normalizes the embedded expected resource to its pinned CRLF byte identity. No PE executable is used. The linked application computes 42 + 7, writes BSS, reads resource 1 in chunks, compares every byte, closes the handle and issues EXIT with the existing magic in RDI. The result is stored in private BSS.

The pinned file is /Diagnostics/APP.ELF, 8196 bytes, SHA-256 `ce063354dcd4f89fc285dd956f2dfabdf49c03b9685af789920bc0ff8788e840`. The diagnostic source reader checks the exact path, regular-file size, read-only release RAMDISK root and device generation before and after bounded reads, then verifies SHA-256. The RAMDISK packer accepts the pinned file only when explicitly supplied. The build wrapper requires the diagnostic profile and flag. The file is outside /Apps. The trusted PacMan loader and authorization remain unchanged.

The parser accepts exactly two page-aligned PT_LOAD entries, RX at the code address and RW at the data address. It rejects other program headers, section tables, dynamic linking, interpreters, TLS, executable stacks, RWX, unsupported addresses, overlapping file extents and invalid entry points. The data segment has four initialized bytes and a zeroed BSS tail. The mapper uses the existing task frame owner and page-table implementation, checks actual access permissions, and rolls back inactive mappings and pending frames on failure.

## Evidence

* Hosted parser: 212 checks, zero failures.
* Hosted task address-space tests verify copied bytes, BSS and stack zeroing, permissions, unmapped guard, teardown, and allocation exhaustion during partial construction. CPU execution is simulated by the existing memory test harness.
* Hosted protected-task, syscall, extended-state, scheduler, termination, exception, timer, Native ELF security and Settings runtime regressions passed. The int80 assembly stack tests passed.
* Production RAMDISK/FAT/VFS hosted mount test: 13 checks, zero failures on diagnostic-verified-ramdisk.img. The read-only root returned byte-identical ELF contents. RAMDISK SHA-256 `a339ba046593cc66a2ad271f9a2f06c769367d1dea1dd6330ef7d9dd92e380c2`.
* An initial RAMDISK test failed the pre-existing PacMan manifest length check because the checkout's unbuilt ESP manifest was 935 bytes. Repacking the test with the pinned 956-byte manifest corrected the failure. The original image and logs are retained in the artifact directory.
* Diagnostic and default-off translation units compiled with freestanding AMD64 flags. Symbol inspection found the S22R37 source reader only in the diagnostic object and no S22R37 loader symbols in the default objects. A clean Public Preview build subsequently passed at 5ad0cccc5395b5bd5aaf738710fa36376394ac66. The release kernel symbol audit and a production VFS mount test confirmed no S22R37 symbols or payload. The release receipt is default-off-receipt.json in the artifact directory. The initial build failed because Git’s sh was on PATH while the Makefile expected cmd.exe. Removing that shell from the build process PATH corrected it. An initial absence test used the legacy ESP image; the release-profile image passed.
* Compiler stack-usage output records 352 bytes for the source reader, 176 for the parser and 320 for map_image. These are individual frames. They exclude nested VFS, SHA-256, interrupts, saved registers and Microsoft x64 shadow space. No whole-chain bound has been established. Existing high-stack Settings/Display paths remain a separate risk.

## Built artifacts

The clean opt-in Public Preview build from 9d70de7df9c20583849f7df971fce35627991595 passed the kernel symbol audit. Its release-profile RAMDISK passed the 13-check production VFS test. The diagnostic source reader and mapper symbols are present in this build. No protected ELF launch is wired into boot.

The independently verified ISO is `D:\CodexArtifacts\S22R37\S22R37-FOUNDATION-NOT-PUBLIC.iso`, SHA-256 `7a2620fe331ee2ff9f7b33c9c8de4c8558e4ec6779a086875b1cd8ccf93afeca`. The kernel SHA-256 is `22dc78fa51d76e79eb859082d09589763b32b70c20f9b05605c97401a68a1232` and RAMDISK SHA-256 is `62225c99c9da2f28885094e735bb4545aebfe733b871bd52f5f1453156c3ebe2`. The ISO was assembled with the repository FAT and ISO tools and carries an explicit diagnostic notice. Its boot catalog and image contents passed offline verification. See diagnostic-receipt.json and the verification reports.

The clean default-off kernel SHA-256 is `b50608273e40e3da8dfd4b945703921af95267bc08e579fe3adb19ea0e74baa6` and RAMDISK SHA-256 is `27fc2310f78aa38d47a2813f07cbec829dd81cfa4211f90b28e28cb572feb578`. The release profile retained the pinned PacMan manifest and executable.

## Qualification boundaries

Gate A has hosted ELF, RAMDISK and offline ISO evidence. Gates Bâ€“E lack managed-guest evidence. Gate F passed for the clean Public Preview build, including kernel symbol inspection and the release RAMDISK absence test. QAC 2.0 reported online with zero reservations and zero QEMU processes during inspection. No reservation or guest was launched.

The mapper is not connected to task registration or the privilege transition. The existing scheduler validates diagnostic payload instruction offsets and completion markers, and its exit path validates a fixed RIP and result layout. The ELF path needs a generation-bound task kind, a validated entry and exit contract, processor-state and RSP0 ownership, resource capability dispatch, and off-stack retirement. Fault and cancellation eligibility must be extended and tested without relaxing the existing checks. No ELF-backed fault or cancellation has been exercised.

## Reproduction

Run `scripts/test-s22r37-protected-elf.ps1 -OutputDirectory <artifact-directory>` with NASM, Python and g++ available. The linker script and build script are under tests/fixtures/s22r37. LLVM ld.lld and llvm-objcopy are required. Run `scripts/run-release-ramdisk-mount-test.ps1 -RamdiskImage <image> -DiagnosticElf <APP.ELF> -OutputDirectory <test-directory>` for the packaged source check.

## S22R38 prerequisites

Integrate the mapped image into the existing scheduler and processor-state lifecycle, then qualify real CPL3 entry, syscall returns, user verification, exit, fault and cancellation with QAC. Capture desktop/PIT, Settings, trusted PacMan and shutdown evidence. Verify a clean default-off release and ISO hashes before considering integration. General ELF admission remains disabled.
