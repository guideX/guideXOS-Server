# S22R47 protected Calculator migration

The diagnostic profile runs a pinned, freestanding Native ELF Calculator at CPL3. The production Calculator continues to launch through the existing desktop AppManager route. PacMan and Navigator retain their existing launch routes.

## Application selection

The desktop All Programs inventory includes Calculator, Clock, Console, ControlPanel, DiskManager, File Explorer, Navigator, HDInstaller, ImgViewer, AppModel, PacMan, Notepad, Paint, TaskManager and Trash. Calculator offers useful arithmetic and a compact graphical interface without filesystem dependencies. Clock needs a time source, Console needs shell services, and image and text applications require file access. PacMan and Navigator remain on their existing routes.

The protected implementation follows the existing Calculator's arithmetic and button interaction. It supports signed integer results from -999 to 999, four operations, chained operations and clear. Division truncates toward zero. Overflow and division by zero clear the display. Decimal arithmetic and the legacy themed interface remain available through the production Calculator.

## Diagnostic launch and capabilities

Build with the S22R47 Calculator qualification profile and press F11 on the desktop. Digits and operators work through the keyboard and the on-screen buttons. Enter or equals evaluates, C clears, Q closes and F triggers the diagnostic guard fault. Titlebar close cancels the owning task. Two instances may run concurrently.

The kernel selects the exact application ID and pinned ELF digest. The manifest in tests/fixtures/s22r47 declares WindowAccess alone, one handle, a 512-byte transfer limit and one code, data and stack page each. The kernel denies resource reads and diagnostic writes. The existing protected window service validates transfer bounds and user mappings and binds tokens to the task identity and generation.

The ELF uses fixed RX code and RW/NX data and stack with an unmapped guard. The normal production build leaves diagnostics off. Arbitrary ELF admission, dynamic linking, general TLS and SMP remain disabled.

## Source

The assembly and deterministic build are in tests/fixtures/s22r47. Run build.py with an isolated output directory to reproduce APP.ELF. The manifest pins its size, digest and fault and exit instruction offsets. Guest qualification and build identities are recorded in the companion qualification report.
