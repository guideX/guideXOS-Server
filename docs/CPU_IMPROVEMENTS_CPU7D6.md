# CPU Improvements — CPU7D6 Verified Kernel and Ramdisk

- Date: 2026-12-25 (Pacific)
- Branch: `CPU_IMPROVEMENTS`, workspace `D:\dev\guideXOSServer_CPU_IMPROVEMENTS`
- Implementation commits: `9eb1fa59` (boot image check), `6c425adc` (refusal reason on screen)
- Evidence: `E:\CodexArtifacts\CPU7D6-20261225`
- Result: every buildable profile refuses a changed kernel or ramdisk. **A replaced bootloader still defeats the check** (§2).

**What changed.** CPU7D5 put the Native ELF admission table inside `kernel.elf`, but nothing checked `kernel.elf` itself. Now the bootloader is built last and carries the size and SHA-256 of the kernel and ramdisk it ships with. It checks the exact bytes it is about to use, and halts if either file is missing or different.

**Not claimed:**

- This is not Secure Boot. No signature is checked and there are no keys.
- There is no rollback protection. An old, complete set of boot files still boots.
- Admitted apps still run in ring 0, and CPU7D4's inspector assumptions A1–A4 still apply.

## 1. The record

`BOOTX64.EFI` contains one 128-byte record (`boot_image.h`):

| Offset | Field |
|---|---|
| 0 | magic `GXOS-BOOT-IMAGE\0` |
| 16 | version (1), then sealed flag (1) |
| 24 | `kernel.elf`: size (u64), SHA-256 |
| 64 | `ramdisk.img`: size (u64), SHA-256 |
| 104 | 24 reserved zero bytes |

Size limits are 64 MiB for the kernel and 1 GiB for the ramdisk. SHA-256 comes from the pinned Mbed TLS source.

**Build order.** `build.ps1` and `build-uefi.ps1` now stage the kernel, packages and ramdisk first. They then hash the staged files, generate the record header, build the bootloader, and check that `BOOTX64.EFI` contains exactly that record, once, and that it still matches the staged files. The record hash is written to `build-identity.txt`.

**Scripts that change the kernel or ramdisk afterwards** must seal the media again with `scripts/seal-boot-image.ps1 -EspDirectory <dir>`. These now do so: `tools/validate_baremetal_pacman.ps1`, `scripts/run-qemu-mc7-gameplay-proof.ps1`, `scripts/smoke-system-service-bridge.ps1` and `scripts/smoke-navigator-kernel.ps1`. They were syntax-checked, not run end to end.

## 2. What it protects, and what it does not

| Change to the boot media | Result |
|---|---|
| `kernel.elf` changed, truncated, or from another build | refused |
| `ramdisk.img` changed or missing | refused |
| Bootloader built without a record | refuses every kernel |
| `BOOTX64.EFI` replaced along with the other files | **boots; nothing detects it** |

The check is as trustworthy as `BOOTX64.EFI`, which sits on the same media. Someone who can rewrite the whole media can also replace the bootloader. Closing that needs the firmware to verify the bootloader (Secure Boot).

## 3. Boot sequence

1. Check the record itself.
2. Read `kernel.elf` once, at exactly the recorded size, into one buffer. Hash that buffer.
3. `LoadElf` parses and copies only from that buffer. It never opens the file.
4. Read and hash `ramdisk.img` the same way. The kernel receives that same buffer.
5. Continue to `ExitBootServices` and the kernel.

`LoadElf` now bounds-checks every header and segment against the buffer and rejects other machine types. An entry point outside the loaded segments used to be tolerated and is now an error.

**On refusal** the screen names the file and the reason, serial gets one line, and the CPU halts before `ExitBootServices`. There is no override.

```
[CPU7D6] boot-image decision=REFUSE file=<name> reason=<reason> policy=halt
[CPU7D6] boot-image decision=VERIFIED file=<name> bytes=<n> sha256=<hash>
```

Reasons: `record-missing`, `record-malformed`, `volume-unavailable`, `file-missing`, `size-mismatch`, `out-of-memory`, `read-failed`, `hash-failed`, `hash-mismatch`, `elf-invalid`.

A missing ramdisk used to boot without it. It now stops the boot.

## 4. Hosted tests

`scripts/test-boot-image.ps1`, 25 checks, all pass. It covers:

- **Production bootloader code over fake UEFI services** (`tests/boot_image_test.cpp`, 126 checks): SHA-256 vectors, wrong size and hash, short, failed and over-reported reads, malformed records and malformed ELFs. ELF images end at an inaccessible page, so an overread ends the test.
- **The record writer, and the real MSVC bootloader** built with and without a record.
- **Wiring** of `efi_main`, the build scripts and every script that restages boot files.
- **36 of 36 mutations rejected**, each removing or weakening one check.

The first version of the test missed three mutations (a read error that still delivered data, and two ELF header bounds). The tests were strengthened until all were caught.

The full hosted suite passes at both `9eb1fa59` and `6c425adc`: 22 of 22 runners.

## 5. TCG guests

Each tampered ISO is a copy of the stock candidate with one edit made in place.

| Run | Edit | Result |
|---|---|---|
| `tcg1-stock-pacman` | none | both files `VERIFIED`; desktop, PacMan launch, clean exit, desktop still running |
| `tcg2-kernel-code` | one bit in kernel code | `REFUSE kernel.elf hash-mismatch` |
| `tcg3-kernel-table` | one bit in the admission table | `REFUSE kernel.elf hash-mismatch` |
| `tcg4-kernel-truncated` | file one byte shorter | `REFUSE kernel.elf size-mismatch` |
| `tcg5-kernel-other` | the preview build's kernel (a different size) | `REFUSE kernel.elf size-mismatch` |
| `tcg6-ramdisk-byte` | one bit in a PacMan picture in the ramdisk | `REFUSE ramdisk.img hash-mismatch` |
| `tcg7-ramdisk-missing` | ramdisk renamed | `REFUSE ramdisk.img file-missing` |
| `tcg8-record-unsealed` | the record's sealed flag cleared | `REFUSE boot-record record-missing` |

In all seven refused runs the serial log ends at the refusal, with no kernel output.

The first round, at `9eb1fa59`, gave the same decisions. It also showed that the screen named the file but not the reason, which led to `6c425adc`. All images were rebuilt and all guests rerun. The first round is kept in `round1-9eb1fa59`.

## 6. WHPX guests and regressions

| Run | Lane | Result |
|---|---|---|
| `whpx1-stock-relaunch` | stock | both files `VERIFIED`; PacMan launched twice, 13 and 8 input events, 226 and 322 frames, both exits `fault=none` and `lifecycle PASS` |
| `whpx2-cpl3` | CPL3 | both `VERIFIED`; `[CPL3] status=passed cycles=3`; PacMan launch, input, clean exit |
| `whpx3-preview` | public preview | both `VERIFIED`; PacMan launch, input, clean exit |

**QAC classifier** (unchanged): `INCOMPLETE` for the stock and CPL3 runs, because no existing PacMan gameplay marker was observed, and `PASS` for preview. CPU7D5 gave the same verdicts. The stock and CPL3 results rest on the kernel's own log lines and the screenshots.

The three `kernel.elf` files are byte-identical to CPU7D5's (§8). The CPU7D5 guard, runtime-stack and admission guest results therefore still describe this kernel, and those lanes were not rebuilt.

## 7. Boot-time cost

Host-side time from the bootloader's first line to the kernel hand-off, against the CPU7D5 stock ISO, measured alternately on the same machine (two boots each):

| | CPU7D5 | CPU7D6 | Added |
|---|---|---|---|
| TCG | 7.71 s, 7.50 s | 10.21 s, 10.14 s | about 2.6 s |
| WHPX | 36.95 s, 36.52 s | 37.96 s, 37.49 s | about 1 s |

Most of it is hashing the 64 MiB ramdisk. WHPX is slow in both versions because of the emulated CD reads. Physical hardware was not measured.

## 8. Artifacts

Lanes were built from `6c425adc` in clean clones with `create-release-iso.ps1 -RequireCleanWorktree`.

| Lane | kernel.elf SHA-256 (same as CPU7D5) | BOOTX64.EFI SHA-256 | ISO SHA-256 |
|---|---|---|---|
| stock | `3afd9966b8f5a92bdd0b9bbaa8a2559a12edf32b0772408831c91da4e0c325ad` | `912a6a4c56b7d3f8661c62886aaa02fe9a07635275e1ef8012c669d30041dd72` | `12ff909ab654f6c007db0330aad1307c6b92a8e050ae68aaf8719b43a68514de` |
| preview | `8694789174729637655101754e401ff9addaa09625c82594a4c7cd8a6ee29792` | `6a0ad49db6ae88870f5ac2a214429740244d0fd14dcb86c560fb4295a922fe47` | `d375a680b86216ef1dfeaf545771c93a9194e865df1b55a66b8aeae1350f6740` |
| cpl3 | `c39f0ce97502d24bd8bed77bd2d26775fc315670896a5b3e5aab3c9bff519678` | `d2c2557a09add02234093a0470fe152363bc1d47dc497f2b285106c795a349d8` | `c9930d3ecb6c3a8cd71b21a4d278906a1e84aa10117b01403f71072ac2203d19` |

| Tampered media | SHA-256 |
|---|---|
| `kernel-code.iso` | `1880dd2aad4ae3861d74ec97caaed312e1682ee9f521d93a1ff7a23d2ec86282` |
| `kernel-table.iso` | `816fb219b13102821410e33139ddc23332d676581ef3afb41a93a1efe68c0934` |
| `kernel-truncated.iso` | `a72dec10a79607f2545f61e6c829a188056d113302cd01946e3b33e6ebbde333` |
| `kernel-other.iso` | `fe2e9f77253e3e4ae4755347c5ac568afd6bff7a8746ba1d39efe2df6705823d` |
| `ramdisk-byte.iso` | `6c3a8b2d12a4a74ecbd6e5862814b7c03c7832447c71c3202a466deb90d16eaa` |
| `ramdisk-missing.iso` | `9784f29192d40d50cbf63b28528ec1f676002dde511f7a885ed38fa7cc87823d` |
| `record-unsealed.iso` | `2a8c2f01e225f33ffeff0da74f952413005c9b9fb2915d3a016da317c4f2ef8c` |

**Preservation:** 103 protected files, including the CPU7D5 images, were hashed before and after the guests and are identical; 86 of 86 match the CPU7D5 record. `E:\dev\guideXOSServer_CPU_IMPROVEMENTS` is still clean at `0db53f2c`. No QEMU process was left running.

## 9. Remaining limits

1. **A replaced `BOOTX64.EFI` defeats everything here** (§2).
2. **No rollback protection.**
3. **Files on a writable root disk are not checked.** Kernels other than the preview profile can mount a disk at `/`. App ELFs loaded from it still need a CPU7D5 admission record, but their resource files are unchecked. Resources shipped in the ramdisk are now covered.
4. **The Development profile still cannot be built** (CPU7D5 §8), so it has hosted coverage only.
5. **`run-qemu-mc7-gameplay-proof.ps1`** now seals its media, but still needs the CPU7D5 admission table step before its apps will launch.
6. **Physical hardware was not tested.**

## 10. Recommended next milestone

**CPU7D7: Secure Boot for `BOOTX64.EFI`.** It closes item 1. The owner first has to decide who holds the signing key and how it is stored.
