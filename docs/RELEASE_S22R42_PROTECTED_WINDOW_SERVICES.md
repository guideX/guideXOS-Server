# S22R42 protected window services

Outcome: `S22R42_PROTECTED_WINDOW_SERVICES_PARTIAL`.

The desktop and protected-process boundary was audited and a proposed design
was documented in [the boundary document](PROTECTED_WINDOW_BOUNDARY_S22R42.md).
The branch adds isolated design predicates and hosted negative checks. They are
not connected to kernel dispatch and do not implement a protected window
service. The accepted S22R41 application and its kernel policy are unchanged.

The remaining work is the window grant and syscall implementation, a bounded
surface and input queue, compositor integration and lifecycle cleanup, an
authenticated graphical pilot, the default-off and diagnostic builds, a new
diagnostic ISO, and managed FXSAVE/XSAVE graphical and isolation qualification.
See [the qualification report](QUALIFICATION_S22R42_PROTECTED_WINDOW_SERVICES.md).
General protected Native ELF remains limited to the pinned diagnostic pilot,
one CPU and the existing bounded capabilities; arbitrary ELF admission,
dynamic linking, general TLS and production graphical migration are unqualified.
