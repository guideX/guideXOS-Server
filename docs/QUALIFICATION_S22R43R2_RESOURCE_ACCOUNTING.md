# S22R43R2 resource accounting

The final ISO SHA-256 is `fee11bf39ef25ed51d26b4a503e27f3d5bb9a590fea26487d6be6758af5fb63d`. The build source is `037ee9fcd9bbe91e456438538dde8b646fb6417e`.

| Gate | FXSAVE | XSAVE |
| --- | --- | --- |
| Ungranted create and redraw | Pass | Pass |
| Peer redraw and close | Pass | Pass |
| Forged and stale handles | Pass | Pass |
| Denied operations preserve window state | Pass | Pass |
| Owner recreation and input | Pass | Pass |
| Normal close, relaunch and five repeat cycles | Pass | Pass |
| Two instances, titlebar cancellation and fault | Pass | Pass |
| Resource baseline and invalid frees | Pass | Pass |
| Counter, movement, exposure and focus | Pass | Pass |
| Legacy interaction and PIT progress | Pass | Pass |

The pinned CPL3 fixture issued the window syscalls through the normal interrupt gate. A diagnostic-only control temporarily removed WindowAccess from the effective caller and supplied a live peer token. The six denied calls returned -1, -1, -9, -1, -1 and -9 respectively. The kernel compared the live windows, pixels, queue contents and geometry across each denial. The fixture then recreated its own window and responded to input. The control is absent from the default kernel.

Each profile logged 17 accounting snapshots, including eight returns to the zero-owned-resource baseline. Baseline free frames were 4096. The baseline had zero protected processes, tasks, windows, surfaces, queues, pending events, service handles, mappings, task stacks, processor-state bytes, live heap blocks and heap bytes. Invalid frees remained zero. A surviving instance retained one window, one surface, one queue, three user mappings, one kernel entry stack, three heap blocks and seven owned frames. The processor-state allocation was 512 bytes for FXSAVE and 832 bytes for XSAVE.

The diagnostic heap checks block membership on free and counts invalid frees. Task frame release checks ownership and rejects double release. Cleanup checked frame deltas and the final heap and task counts. Service handle counts stayed zero in the tally runs. Denied creation exercised the no-grant path.

| Profile | QAC reservation | Cleanup |
| --- | --- | --- |
| FXSAVE | `afe8399674b546508566aeeb20ed84eb` | Owned guest exited, reservation released |
| XSAVE | `d0aa7f59adbd41a8bf228ce32e9e50fe` | Owned guest exited, reservation released |

QAC 2.0 was healthy. Live executable paths and start times matched the reservations. Final census showed zero QEMU processes, foreign processes, managed sessions, queued reservations and blocked reservations. The original data image remained unchanged.

[Guest verification](evidence/s22r43r2/guest-verification.json) contains numeric snapshots. Per-profile summaries, serial excerpts, decoded counter values and screenshot manifests are in [the evidence directory](evidence/s22r43r2). Full serial and QMP logs and original screenshots are in the delivery.
