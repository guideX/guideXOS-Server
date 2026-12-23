# S22R51R4 protected Notepad qualification

Outcome `S22R51R4_QAC_ATTESTATION_BLOCKED`.

All 114 R3 release inventory files matched SHA-256. The R3 bundle verified with complete history. R3 source was cea2e6ccaf0f443f79fe8d4a1784cb3d786209a7. The diagnostic binary was built at 232dbc562ef795f141513e5506dcecb2ce6f5ad3. Subsequent changes contain qualification documentation, scripts and tests. The preserved production build has diagnostics off.

R3 recorded 20 passing hosted checks and four successful FXSAVE/XSAVE boots. The functional and cleanup evidence remains in the R3 qualification directory. Both profiles saved alpha\nbeta (SHA-256 bbfb79e82216bd2db1ad2c507d44ddf80aeb12f64f9562056afe93aad43154d9) and reopened and saved alpha\nbeta\ngamma (SHA-256 f3220283d05d1ff2ae350cfe9e0e367cb5aef46e10efb203c8a53c678e2218c8). QMP guest shutdown and offline FAT checks establish clean-shutdown persistence only. Crash durability remains untested.

The R3 coordinator log confirms four child registrations. Each guest recorded a single matching PID, executable and start time, verified owner and successful release. QAC nevertheless reported degraded. These runs do not satisfy exclusive attestation. A new paused QEMU diagnostic through qac run reproduced the same discrepancy with one matching PID. Its reservation was released and the final census was empty. No new guest qualification boots were performed because admission remained degraded.

## QAC maintainer handoff

The observed list reports zero reservations and the registered PID as foreign while inspect reports Running and Verified. The PID, path and start time match. In QAC source at e645cc5, OrderedEntriesLocked sorts active entries before terminal entries and then applies TakeLast(200). When at least 200 terminal entries exist, active entries can be omitted. ClassifyQemuProcesses uses GetReservations, which uses that bounded ordering. This is a concrete source defect consistent with the live observation. Verify the running binary against source before deployment and add a regression with more than 200 terminal entries. Keep all active reservations in classification and bound only history. Verify foreign processes still block admission. No coordinator files or state were changed here.

Evidence and final census are in docs/qualification/s22r51r4. Following maintainer correction, rerun managed FXSAVE and XSAVE A/B with healthy status throughout and verify release and offline document hashes.
