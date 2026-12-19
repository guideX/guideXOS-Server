# S22R40 protected application pilot

Manifest Viewer (`com.guidexos.manifestviewer`) displays the authorized PacMan
manifest over the bounded diagnostic serial service. The image reads resource 1
in chunks of 128 bytes, normalizes CRLF, and reports completion through its
private result page. It rejects an undeclared resource and a retired handle.
The existing graphical applications remain on their current paths.

The opt-in diagnostic build selects the pinned image and routes its application
ID through `native_elf::launch`. The launch driver authenticates a snapshot
from the read-only release RAM disk before mapping private RX code, RW/NX data
and stack, and an unmapped guard. The authenticated image receives the
Manifest Viewer capability. It permits only resource 1 read operations and
bounded serial output. Handle ownership includes task generation. There is no
filesystem path, window, or privilege inheritance grant.

The qualification driver uses the existing two-slot scheduler and lifecycle
reaper. It launches two instances, exercises controlled fault and cancellation,
and launches again. The fixed exit instruction and private result are checked
against the pinned image. The default build leaves the diagnostic disabled.

Build and run hosted checks with `scripts/test-s22r40-pilot.ps1 -OutputDirectory
<directory>`. The identity and limits are recorded in
`tests/fixtures/s22r40/manifest.json`.

General protected ELF admission, dynamic linking, TLS, SMP, graphical services,
and migration of production applications remain unqualified.
