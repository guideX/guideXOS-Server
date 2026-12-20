# S22R42R3 QAC recovery and protected window qualification

Outcome `S22R42R3_QAC_RECOVERY_BLOCKED`.

The existing R42R1 diagnostic ISO remains the candidate. Its SHA-256 is
`6dfa1937f16568069977b6829d2457411ae340e8ab6f12afb3a8f2b155938e2f`.
It was built from clean source `f86a0c53fda027461477f78baeb17bf8d120daeb`.
The R42R2 copy matches the R42R1 original. The embedded UEFI boot image
verified against the delivered inventory.

QAC 2.0.0 remains online with one recovery-required reservation and no
queued requests or QEMU processes at the recorded census. The launch
outcome for reservation `a8fb667bd6e2476f83511e107fa0e64f` is unknown.
No new guest requests were submitted in R42R3. Both profiles remain
unqualified. The runtime and accepted artifacts remain unchanged.

The QAC maintainer must reconcile the original launch using authoritative
evidence and an authorized QAC recovery procedure. The installed QAC
interfaces provide no supported force-retirement operation for this state.
See [the qualification report](QUALIFICATION_S22R42R3_PROTECTED_WINDOW_RUNTIME.md)
and [QAC evidence](evidence/s22r42r3).

The recovery bundle and SHA-256 inventory accompany the external delivery.
Main remains at `798ba6aa64aa510e293937c2088c6495864942e4`.
S22R43 has not started.
