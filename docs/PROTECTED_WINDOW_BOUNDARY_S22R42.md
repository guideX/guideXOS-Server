# S22R42 proposed protected window boundary

Status: design and hosted predicates only. There is no protected window ABI,
grant, syscall, surface, event queue, or graphical application in this branch.
The predicates are not authorization and must not be enabled as a service.

## Existing desktop and trust boundary

The bare-metal desktop invokes `KernelCompositor` from its input and frame
paths in `kernel/core/desktop.cpp`. The compositor stores raw `KernelWindow*`
entries; each window stores a kernel `KernelApp*`, and widgets can store raw
icon pointers. Registration assigns a compositor ID and focuses the new
window. Unregistration drops the raw pointer and may synchronously call blur
and focus virtual methods. Application creation, destruction, title and widget
management are kernel-owned in `kernel_app.cpp`.

The compositor invokes the owner's virtual draw method with screen coordinates;
kernel drawing routines use the framebuffer. The owner can execute privileged
code, retain pointers and use framebuffer helpers. Those assumptions cannot be
passed to an untrusted ELF. Rendering an adapter also needs clipping against the
actual client and screen bounds, including movement, resize and exposure; the
existing callback alone does not provide a protected clipping boundary.

Mouse input uses topmost visible, non-minimized hit testing. Mouse down focuses
the hit window and the compositor calls the owner for client events; movement,
up and wheel are also routed by hit test. Keyboard down and character events
are sent to the current focused owner's virtual methods. Focus transitions call
blur/focus synchronously. Protected routing must account for titlebar controls,
drag state, mouse capture semantics, overlays and focus changes, including
events already queued. A window's destruction must remove every compositor
reference and pending event before its adapter or surface is freed. Legacy
paths and their callbacks must continue to work.

The S22R41 grant has only resource-read and diagnostic-write bits. Its resource
service uses kernel-selected caller identity and generation, bounded user copies
through page-table validation, and task-owned opaque handles. The protected
task's normal and selective off-stack cleanup paths close resource handles
before releasing mappings. Neither path currently retires windows. Copies rely
on one vCPU, the protected interrupt-gate context and no concurrent teardown.

## Candidate design, not an ABI

Add an explicit window capability and policy limits to the authenticated
manifest, then dispatch versioned scalar requests using the already validated
caller, never a user-supplied owner. A kernel-owned adapter could hold the
`KernelWindow`, surface and queue, expose only a non-pointer opaque token, and
translate compositor callbacks into value-only events. The adapter must never
call user code from CPL0. Registration, rollback and removal need a documented
desktop-owner synchronization protocol; compositor callbacks and task reaping
must not race or recursively free the adapter.

Candidate operations are create, bounded pixel upload, poll event, invalidate,
and close. The implementation must validate an entire user range with the
existing task page walker, copy into kernel staging before mutating visible
state, and reject invalid or partial requests atomically. Range predicates alone
do not establish mapping ownership or permissions. Validate row strides and
products without overflow and clip every presentation to the client and screen.
No user pointer, callback, physical framebuffer address, or writable shared
mapping may cross the boundary.

The hosted candidate predicates use one window per task, two overall, maximum
512 by 256 pixels at four bytes per pixel, 512-byte transfers and 32 queued
events. These are proposed ceilings, not a granted policy. Reject full tables
and queues deterministically. Tokens must not repeat while any stale value can
be presented, and must bind to task identity and generation. Purge keyboard
events on blur or define an equally strict documented focus-epoch rule; never
transfer an old queue to a newly focused or recycled window. Mouse events must
be derived from trusted hit tests, and a close must invalidate the token, purge
the queue, unregister the adapter and release the surface in a safe order.
Fault, cancellation, normal exit and creation rollback must use the same
idempotent retirement path before process cleanup is reported complete.

The predicate tests cover numeric bounds and owner comparisons only. They do
not test real user mappings, queue behavior, concurrency, rendering, focus,
resource accounting, or a guest. The values and wire representation are not
frozen; no syscall numbers or binary layouts are allocated here.
