# REXX RECOVERY3 — Runtime Bridge

## Build and shell boundary

REXX is an opt-in AMD64 kernel build path. REXX_INTEGRATION defaults to 0; the opt-in adds ten C11 interpreter units and three uniquely named C++ bridge objects under the isolated obj/rexx directory. C objects inherit current freestanding, security, architecture, dependency-profile, and no-SIMD flags. Only those C objects map malloc/calloc/realloc/free to guidexos_rexx_*; no existing Mainline allocator or frame-owner rule is replaced. C/C++ interfaces use extern C where required. A clean full build with REXX_INTEGRATION=1 succeeded; the default build dry-run contains no REXX objects. Frozen release scripts and package allowlists were not changed; release integrity and PacMan-only Native ELF policy tests passed.

When this option is enabled, the shell parser recognizes rexx and resolves script paths with the shell's existing current-directory resolver. The line tokenizer is bounded to 255 bytes and 16 arguments. It owns one allocation for argv and token storage and releases it after the synchronous command returns.

## Runtime remains fail-closed

The recovered CLI creates invocation-local output, parser, bytecode, and VM state and has cleanup paths for failures. Hosted bridge tests invoke the real CLI with an invocation-owned ADDRESS callback and verify normal completion and RC propagation. The production shell command does not yet call that CLI. It returns RC 127 and reports that execution is disabled pending private-stack ABI qualification. This is intentional: no private REXX stack switch or current-source cumulative stack proof has been accepted. No interpreter state is left running after a rejected shell invocation.

The existing voluntary context switch and CPL3 lifecycle stack routines were audited, but neither provides a qualified per-invocation REXX stack. The voluntary switch is for separate kernel contexts. The lifecycle helper uses a shared 16 KiB stack and is tied to the protected-task lifecycle. A private REXX stack must have explicit ownership and exact restoration, and the full call chain must fit with ABI and fault-path margin before shell execution can be enabled.

## Allocation and teardown

kernel/shell/rexx_alloc.cpp maps each REXX allocation to Mainline's kernel heap and records a size/cookie header. calloc checks multiplication overflow and clears the requested bytes. realloc preserves the original allocation when replacement allocation fails. free validates the header and updates per-adapter counts. The hosted allocator regression passed zeroing, overflow, preservation, failure, release accounting, and kernel-heap allocation failure checks. Interpreter-level ASan/UBSan qualification passed; MinGW could not link its sanitizer runtimes for these bridge-specific tests, so the bridge and allocator were not sanitizer-qualified.

## VFS script loading

The kernel loader uses Mainline VFS through the current C ABI bridge. It resolves relative paths through the shell cwd resolver, checks VFS_MAX_PATH before open, calls open with OPEN_READ, distinguishes VFS_ERR_NOT_FOUND using last_open_status(), then uses file_size/read/close. Reads are capped at the existing REXX_OS_MAX_SOURCE_BYTES limit of 16 MiB; short reads are continued and a zero read before the advertised size is an error. All opened handles and partial buffers are released on failure. Hosted mock tests passed relative-path resolution, OPEN_READ-only behavior, short reads, oversized path rejection, missing-file status, and other open errors. No live guest VFS read was claimed.

## ADDRESS KERNEL policy

The callback accepts only environment KERNEL (ASCII case-insensitive) and the exact lowercase command version, with optional leading/trailing ASCII spaces. It rejects tabs, NUL bytes, overlong commands, mixed-case command text, arguments, and all other environments with RC 127. The approved action calls only the dedicated read-only version writer and returns RC 0. It never forwards input to the unrestricted shell parser or command dispatcher.

Hosted bridge tests exercised the actual CLI callback with allowed and rejected scripts, checked RC 0/127, and confirmed the version side effect occurs only for the approved input. Direct malformed-input tests covered overlong, embedded-NUL, mixed-case, argument-bearing, tab-containing, and unsupported-environment requests. Because shell execution remains disabled, this policy is tested as the production callback and CLI boundary, not as an enabled guest script path.