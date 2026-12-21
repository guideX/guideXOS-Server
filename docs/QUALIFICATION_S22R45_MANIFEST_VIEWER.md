# S22R45 Manifest Viewer qualification

Outcome `S22R45_MANIFEST_VIEWER_ACCEPTED` for the pinned graphical diagnostic fixture.

The integrated starting point was `eba2a1a53247e5d52aeb40a85d0033b8bd9a4957`.
The builds used clean source `dd4603fd6c5584f2287dbbb60fbc349479ba396d`.
Subsequent commits change the guest runner, verification and documentation only.
The exact qualified ISO SHA-256 is
`ee75d4211b36993c5dbe79e35b429f5f085e6ecbf76c1a298394d6e3a137980b`.
The Viewer ELF SHA-256 is
`5523c8dfed4d31b439fb2f8aa575febca13d3a1ad3a8142e2ee9ef042172e5a6`.

Both profiles passed on this ISO through managed QAC reservations. The
reservations exited with code 0 after owned QMP quit. The source data image
remained unchanged. Evidence is in [the profile captures](evidence/s22r45/SHA256-INVENTORY.json)
and the external delivery at `D:/CodexArtifacts/S22R45/delivery`.

| Gate | FXSAVE / XSAVE evidence |
| --- | --- |
| A | F11 invokes the protected application policy, followed by authorized launch and window creation. |
| B | The pinned image is authenticated before mapping. The Viewer runs the syscall path and its guard fault records CS 0x23, CPL3. |
| C | The screenshot shows the Viewer, PacMan app.json, read-only and 956 B summary. The fixture reads the authorized resource and checks its length before displaying its fixed bitmap. |
| D | Keyboard events identify the focused task. Q closes and F faults the focused Viewer. |
| E | Mouse events identify the selected task. Legacy focus switching and taskbar refocus restore Viewer selection. |
| F | The moved screenshot shows the titlebar and both surfaces at their new overlap. The survivor responds after exposure. |
| G | Two distinct task identities and CR3s coexist. Selection changes remain with the intended instance. |
| H | The guest probe denies window and resource access with the respective grant removed and rejects a guard-page upload buffer. Cross-owner lookup is denied. |
| I | A Viewer guard read faults at CPL3 and its resources are reaped while the peer remains live. |
| J | The compositor titlebar close requests cancellation of its owner. The survivor accepts another selection and closes normally. |
| K | Normal Q close, F11 relaunch and three further close cycles pass. |
| L | Each zero-process reaping snapshot matches its preceding baseline, including windows, surfaces, queues, events, handles, mappings, stacks, state, heap and frames. |
| M | Desktop rendering, File Explorer mouse selection and keyboard navigation continue. PIT heartbeats advance. |

The denial probe uses the live Viewer caller at its first upload and invokes
the service with a restricted copy of its grants. The invalid buffer probe
also runs in the kernel against the live caller. These are guest-side
kernel-driven probes. The pinned Viewer itself does not issue those negative
requests. The cross-owner creation check also executes in the kernel.
Tally Counter's earlier CPL3 negative fixture remains evidence for the shared
boundary only.

The task creation path requires RX code, RW/NX data and stack, an unmapped
guard and supervisor-only kernel mappings before a task becomes runnable.
The service validates user mappings for copies. The guest exercised valid
copies and the invalid buffer probe. Process and generation bind window
tokens and teardown. The captured baseline has 4096 free frames and zero
invalid frees. After File Explorer opens, its two heap blocks are included
in the new baseline.

The first runs exposed two runner expectation errors. Baseline counts were
corrected for a live survivor, and Viewer selection was used for the
legacy refocus check. Original runs remain under the external artifact root.
The final successful runs are `fxsave-v3` and `xsave-v3`. No production
runtime defect was found.

Production uses the Public Preview PacMan-only profile. Viewer qualification
instrumentation is opt-in. General protected Native ELF readiness remains
unqualified. Arbitrary ELF admission, dynamic linking, general TLS and SMP
remain outside the supported contract.
