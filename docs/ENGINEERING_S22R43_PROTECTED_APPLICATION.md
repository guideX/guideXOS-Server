# S22R43 protected application expansion

## Scope and baseline

The implementation builds on S22R42R1, whose graphical runtime remains
unqualified in a guest. The R42R3 findings and QAC recovery reports preserve
the earlier admission failure. No historical reservation was retried and no
QAC correction was deployed. Fresh reservations may be used when QAC reports
healthy admission.

The R42R1 recovery bundle verified with complete history. Its SHA-256 is
`c8f36157776d0f528bce2c5e5ebb58abb900b170d0dcc4f2b26b0b4abd3dc3c9`.
All 79 entries in its delivered inventory matched size and SHA-256. The
implemented runtime commit `f86a0c53fda027461477f78baeb17bf8d120daeb`
is an ancestor of the S22R43 branch. Main remains at
`798ba6aa64aa510e293937c2088c6495864942e4`.

## Application audit

The desktop Calculator provides useful integer arithmetic but its existing
GUI messaging and C++ library dependencies exceed the protected ABI. Clock
requires a time source. Console depends on shell and command services.
Image Viewer requires file access and decoding. PacMan was excluded from
migration as requested.

The selected Calculator function is a bounded tally counter. It provides
increment, decrement and reset for values from 0 through 999. The small
freestanding implementation uses only the window grant. It draws a
240 by 96 client surface and accepts keyboard and mouse input. F11 launches
an instance, plus and minus adjust the count, R resets, Q closes and F
exercises fault cleanup. The three on-screen buttons also adjust the count.
Each instance owns its private state.

## Admission and lifecycle

The explicit S22R43 diagnostic profile selects
`com.guidexos.tallycounter` and its pinned ELF at `/Diagnostics/APP.ELF`.
The existing S22R42 Manifest Viewer remains available in its original
profile. The fixed-page diagnostic loader selects one authenticated payload
per build. The tally profile allows two independent instances concurrently.
The kernel verifies the immutable source, exact SHA-256 and size, fixed
ELF load plan and policy before creating a task. Code is RX and data and
stack are RW with a guard page. Dynamic linking and arbitrary ELF admission
remain unavailable. The window service checks the application capability
and explicit window grant, and binds handles to task identity and generation.
The counter has no resource-read or diagnostic-write grant.

The existing task lifecycle retires windows on close, cancellation and
fault. Titlebar close requests cancellation of the owning task. The
diagnostic profile is default off. There are no SMP or general TLS changes.

The first managed guest runs exposed a missing capability in the user-copy
validator. The corrected validator accepts the counter for bounded copies
while the resource operations explicitly deny it. Both profiles were rebuilt
and rerun after this correction.

## Runtime integration review

Static review found that unsigned compositor origins caused a partially
off-screen protected surface to disappear. The adapter now clips each
axis against the framebuffer and adjusts the source offset. Hosted tests
exercise negative origins, right-edge clipping, empty extents and extreme
signed coordinates. The existing queue tests cover overflow, focus reset
and owner generation checks. Actual compositor ordering, input routing,
task teardown and framebuffer behavior still require guest evidence.

## Hosted verification

The counter ELF is built with NASM and LLVM and pinned in
`tests/fixtures/s22r43/manifest.json`. The hosted Unicorn test executes
its actual instructions against a bounded window ABI model. It checks
keyboard and mouse behavior, rendered frames, reset, independent owners,
capacity, invalid upload bounds, denied grants, allocation failure,
normal exit and fault cleanup. Model tests do not establish live kernel
allocation or compositor behavior. The existing C++ runtime tests cover
window predicates, queue behavior, launch policy and lifecycle contracts.

## Guest gates

The S22R42 gates remain dependent on the exact diagnostic ISO and fresh
QAC-managed admission under both FXSAVE and XSAVE. Required evidence is
listed below. Each gate needs an observed result before qualification.

| Gate | FXSAVE and XSAVE observations | Remaining evidence |
| --- | --- | --- |
| A | Authorized launch and window creation logged | None for launch |
| B | Pinned image launched and user fault recorded at CPL3 | Dedicated admission rejection on altered image |
| C | Visible counter and changed digits captured | Movement and exposure redraw |
| D | Keyboard event and changed digits captured | Broader focus transitions |
| E | Mouse delivery logged | Verify button action and focus routing visually |
| F | Two windows created, one closed and the other faulted | Extended isolation checks |
| G | Cross-owner lookup rejection logged | Guest ungranted syscall denial |
| H | User page fault and affected task cleanup logged | Verify surviving window and resources in a dedicated run |
| I | Pending | Titlebar cancellation and queue cleanup |
| J | Normal close and relaunch logged | None for observed relaunch |
| K | Desktop and PIT heartbeats observed | Legacy application interaction |
| L | Pending | Counter-specific resource and frame baseline comparison |

## Build and evidence

The final build source is `b79516b2d274e10a7905a811485daf158d666c87`.
Both builds reported a clean source tree and successful completion.
Default build ID is `7dd6b63e-f69b-4863-91d7-8eb73c25bd3d` and diagnostic
build ID is `28057eb3-56f3-4f73-adc4-29e79b153ce7`. The default kernel
flags contain only the public preview security profile. The diagnostic
ISO SHA-256 is
`4f1a74b6c573e2b2172ce6dde633e2fb11ccdd2bfe446d3d9bfea85969b2cab1`.
UEFI no-emulation boot and the embedded FAT image were verified.

Fresh exclusive QAC reservations were admitted for both profiles. Each
recorded its owned QEMU identity, exited with code zero and released its
reservation. The source data image was unchanged. The first run before
the user-copy correction timed out on rendering and was also released.
The final run captured serial logs and screenshots under
`guest-r2-fxsave` and `guest-r2-xsave` in the external delivery.

## Outcome

`S22R43_PROTECTED_APP_HOST_QUALIFIED_GUEST_PENDING`

Hosted checks and builds pass. The managed guest observations above are
partial and do not constitute graphical acceptance. Remaining gates depend
on the unqualified S22R42 runtime and continued healthy QAC admission.
