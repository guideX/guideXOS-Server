# S22R42R1 protected window ABI and ownership

The diagnostic implementation is gated by `GXOS_ENABLE_S22R42_PROTECTED_WINDOWS` and the existing protected execution, resource and security diagnostic gates. Default builds leave it disabled. The authenticated Manifest Viewer receives the window grant through the launch policy. Other callers are denied.

## Calling convention

Use `int 0x80` with RAX set to the operation, RDI to ABI version 1, RSI to the object or width, RDX to the buffer or height, and RCX to the byte length. RAX returns a signed result. Negative results are errors.

| Operation | Arguments | Result |
| --- | --- | --- |
| Create 0x1101 | RSI width, RDX height, RCX 0 | Opaque handle |
| Upload 0x1102 | RSI handle, RDX input pointer, RCX byte length | 0 |
| Poll 0x1103 | RSI handle, RDX output pointer, RCX 20 | 1 event, 0 empty |
| Redraw 0x1104 | RSI handle, RDX 0, RCX 0 | 0 |
| Close 0x1105 | RSI handle, RDX 0, RCX 0 | 0 |

Upload begins with five little-endian uint32 values, x, y, width, height and stride. Pixel bytes follow immediately in XRGB8888 order. The entire request must fit in 512 bytes and match the declared stride and height exactly. Stride must be a multiple of four and cover the row. Rectangles must fit within the surface. The kernel copies the complete request into staging and validates it before modifying the surface.

Poll writes a 20-byte event containing uint32 type, int32 x and y, uint32 value and modifiers. Types are None, Focus, Blur, KeyDown, KeyChar, MouseMove, MouseDown, MouseUp, Wheel and Close, numbered 0 through 9. Mouse coordinates are client relative. Button events carry the button in value. Wheel values use the uint32 representation of the signed delta. Empty polls write a zero event. A failed output copy leaves the queued event intact.

## Ownership and lifetime

Handles are opaque monotonically allocated values bound to the kernel-selected process identity and generation. Tokens are never reused during the service lifetime. Each task may own one window, with two windows globally. Surfaces are limited to 512 by 256 and 512 KiB, subject to desktop size and a minimum width of 200. The kernel owns all pixels and compositor adapters. No framebuffer, kernel address or callback crosses the boundary.

The compositor routes focused keyboard and hit-tested mouse events through its existing callbacks. Each window has a 32-event queue. Full queues drop the newest event. Focus and blur clear the queue and enqueue the new focus transition. Closing removes the slot and unregisters the adapter before releasing its storage. Task cleanup retires all owned windows alongside resource handles. Titlebar close requests cancellation of the owning pilot and retires its window.

The implementation assumes the existing single-vCPU interrupt-gate and desktop serialization model. The graphical pilot and these integration paths still require managed guest verification. See the qualification report for outstanding gates.
