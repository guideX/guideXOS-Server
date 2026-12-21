# S22R45 Manifest Viewer release

`S22R45_MANIFEST_VIEWER_ACCEPTED`

The pinned graphical Manifest Viewer passed FXSAVE and XSAVE on the
integrated S22R44 source with opt-in qualification instrumentation.
See [qualification](QUALIFICATION_S22R45_MANIFEST_VIEWER.md) for gate evidence
and the scope of the guest denial probes.

The shared protected window boundary retains its S22R43R2 Tally Counter
qualification and passes the Viewer ownership and cleanup checks here.
Production diagnostics remain off and production application defaults remain
unchanged. General protected Native ELF readiness remains unqualified.

Local main remains `eba2a1a53247e5d52aeb40a85d0033b8bd9a4957`.
GitHub main was verified at `798ba6aa64aa510e293937c2088c6495864942e4`
after the ordinary SSH push failed with `Permission denied (publickey)`
and exit 128. No credentials, remote URLs or history were changed.
S22R45 remains isolated on `codex/s22r45` for review.

The external delivery is `D:/CodexArtifacts/S22R45/delivery`. It includes
the diagnostic ISO, ELF, build receipts, SHA-256 inventory, guest evidence,
hosted results, QAC census and verified recovery bundle.
