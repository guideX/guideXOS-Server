# RECOVERY9R3 acceptance

**Outcome A — PASS for the declared supported scope.** Four fresh terminal guests passed on the corrected native ELF. A separate public-preview compatibility guest passed the CPL3 lifecycle. The unsupported boundaries below remain unqualified.

## Baseline and identity

The isolated worktree started at local `d75b3981928c59a0fa9b716223ea3b5b23346770`. The actual published RECOVERY9R2 ref was `28bdc286e29334660c4a7c9cff6de98b25d9692f`. Both have tree `0b8e7f3351ff35b333c7dbca6d08292f3ce68576`. Full Git fsck passed. Existing worktrees and commits were preserved. Mainline and the original REXX checkout were left unchanged.

The corrected R2 kernel source was retained. The rebuilt default and native ELF hashes match R2 exactly. PE comparison excludes only the COFF timestamp and optional-header checksum. The guest loads the ELF, whose full hash is checked. The native diagnostic build and the separate lifecycle profile have different ELF hashes and are qualified separately.

| Artifact | SHA-256 |
| --- | --- |
| Default ELF | `f6172c32dc180c9b536d2fd388a850a9d43b66ebf91247d60db9b8a98bf68f59` |
| Default PE | `6d642eb0b8e362e75864022b8a19ebdd26a486110045dcc019fd82e97b30d5d9` |
| Native diagnostic ELF | `87f16879267fde46244f4c25e2ab857c5679f99370433d1dab33e9b684cab4d6` |
| Native diagnostic PE | `5fd71506114bd14f8031f90d6dceced534694f0c989945808a7eb5e5754073e3` |
| Lifecycle ELF | `36df7f7579b3ff44e1569c38d737125680ea1dc5b99f8ffaab94daa1f5ccfa03` |
| Lifecycle PE | `0645362e413a1dbcd043cf41a661637f81166894b5b14fbd8787669608c44d65` |

## Native results

| Scenario | Result | Evidence |
| --- | --- | --- |
| Hardware #DF / IST5 | PASS | QEMU vector 8, hardware delivery, IST landing and terminal halt |
| CPL0 #UD / IST3 | PASS | QEMU vector 6 at the UD2 site, IST landing and terminal result |
| Nested same-IST3 | PASS | Two hardware #UD deliveries at the ordered diagnostic sites, terminal result |
| NMI / IST6 | PASS | QMP inject-nmi, QEMU vector 2, IST landing and terminal result |
| CPL3 lifecycle | PASS | Separate compatibility profile, #PF/#UD/#GP/repeated #PF, reaping and normal 0x80 exit after each |

The lifecycle verifier checks frame identity, ownership, kernel CR3 restoration, frame baseline, verified cleanup and subsequent normal launch and exit. The R2 CPL3 evidence is retained in the [R2 evidence](evidence/recovery9r2/compat/) and the [R2 native PF record](evidence/recovery9r2/native-pf/). The R2 PF record identifies the same native ELF. The R2 compatibility trace identifies the same lifecycle ELF and shows IRQ0 in the kernel continuation.

Hardware delivery is checked using QEMU trace `i=0` and CPL, with the diagnostic site checked for #UD. Software INT delivery does not qualify as a hardware exception. The #DF frame RIP is not treated as a restart address.

## Handoff and boundaries

Both assembled IST entry variants keep IF clear along the protected handoff. The shared kernel continuation restores saved flags after leaving the guarded entry range. The assembled regression rejects an injected early flags restore. Architectural IRET paths remain governed by the interrupted frame. The R2 trace and the identical compatibility ELF support the observed continuation placement.

Different-IST nesting and entry/release windows were reviewed against the ownership and guarded-range logic. The offline nesting model passed. Native qualification remains open for different-IST nesting and asynchronous entry/release windows. Faulting IRET and NMI blocking lack a bounded supported diagnostic. #MC/IST7 lacks qualified emulator injection. SMP lacks a supported profile and the owner state is single-CPU. These cases are NOT_RUN.

## Regression and safety

The hosted ownership, guarded-memory, handoff, bridge, protected-task, timer and Native ELF policy tests passed. Opt-in, PF and timer stack audits passed. IST1 bounds were 1,104, 1,088 and 1,120 bytes respectively. The timer IST2 bound was 920 bytes. The synchronous compile bound was 68,304 of 1,048,576 bytes.

Default-off and opt-in AMD64 PE/ELF builds passed. Default-off symbol isolation and diagnostic isolation passed. Shell RC remains 127, REXX_INTEGRATION defaults to 0, and VM execution remains disabled. No release ISO or Mainline merge was made. Emergency-stack results do not establish complete normal-stack qualification.

## QAC and evidence

Each successful scenario used a fresh exclusive QAC grant and a separate guest. The records show child exit and reservation release. Earlier bounded attempts are retained as unsuccessful attempts. One NMI attempt timed out connecting to QMP. Its verified owned child was subsequently stopped through QMP and the QAC log records release. No foreign QEMU process was terminated. The final coordinator snapshot showed zero reservations and zero managed sessions.

The [evidence archive](REXX_RECOVERY9R3_EVIDENCE.zip) contains per-scenario serial and QEMU traces, QAC logs, run records, verifier outputs, build manifests, audit results and regression logs. Its SHA-256 is `e85100b2929a2b347ed4107be4db22473d832fb33e7cb3064016f6fa850792ec`. The archive includes a file hash manifest. Unrelated coordinator listing details are omitted from published run records. Original local records remain in the build evidence staging directory.

See the [scorecard](REXX_RECOVERY9R3_SCORECARD.json) for the exact scenario hashes and scope. The new verification and QAC scripts are in `scripts/`. Use a fresh output directory for each build, regression run and guest.
