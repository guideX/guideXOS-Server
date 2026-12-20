# S22R42 runtime status after S22R43R1

Outcome `S22R42R1_PROTECTED_WINDOW_RUNTIME_PARTIAL`.

The separate S22R42R1 Manifest Viewer candidate is
`S22R42R1-WINDOWS-NOT-PUBLIC.iso`, SHA-256
`6dfa1937f16568069977b6829d2457411ae340e8ab6f12afb3a8f2b155938e2f`.
Its source is `f86a0c53fda027461477f78baeb17bf8d120daeb`.
The candidate and the S22R43 tally have separate evidence and identities.

| Gate | FXSAVE | XSAVE | Evidence or limitation |
| --- | --- | --- | --- |
| A | Pass | Pass | Viewer authorized window creation |
| B | Pass | Pass | Pinned CPL3 execution and user fault |
| C | Pass | Pass | Viewer movement, overlap and exposure screenshots |
| D | Pass | Pass | Focused viewer keyboard close and fault |
| E | Pass | Pass | Viewer mouse selection and focus switching |
| F | Pass | Pass | Two viewers with independent selection state |
| G | Partial | Partial | Cross-owner lookup denied; ungranted window syscall remains untested in guest |
| H | Pass | Pass | Viewer fault cleanup and surviving viewer selection verified |
| I | Pass | Pass | Titlebar cancellation and cleanup |
| J | Pass | Pass | Close and relaunch |
| K | Pass | Pass | Separate viewer and File Explorer focus runs, keyboard selection and PIT progress |
| L | Partial | Partial | Task cleanup observed; complete resource baseline comparison remains open |

The S22R42 candidate has its own managed guest runs in the delivery.
The candidate runs establish the table's passes independently. No
acceptance is transferred between binaries. Historical reports remain
unchanged.
