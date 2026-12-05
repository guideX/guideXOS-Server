# JS136 Hosted Abnormal-Exit Investigation

**Outcome A — `JS136_HOSTED_EXIT_REGRESSION_RESOLVED`**

JS136 traced the hosted `0xC000041D` exit to compositor thread teardown racing
with CRT static destruction. The JavaScript production code was not the source
of the fault. `Lifecycle::stopCompositor()` waited two seconds, ignored a
timeout, and removed the process record while `ProcessTable::spawn()`'s
detached compositor thread could still be in the Windows message pump. The
main thread then returned from shutdown and destroyed process-global state
while the compositor could still dispatch a window callback. The narrow fix
keeps sending the existing stop message and waits for the compositor entry to
finish before lifecycle teardown continues. The hosted smoke checks now assert
that worker completion and the application exit code are both normal.

No QEMU, QAC, guest execution, kernel changes, or release packaging were
performed.

## C0 — Repository and recovery safety

- Repository: `D:\dev\guideXOSServer_NAVIGATOR_JAVASCRIPT`
- Branch: `NAVIGATOR_JAVASCRIPT_SUPPORT`
- Starting local HEAD: `f81823469ee54a9e579babaca88c9bccc8cdc172`
- Starting worktree: clean; parent ancestry and `git fsck --full --no-reflogs --connectivity-only` passed.
- The ignored `third_party/mbedtls/` checkout was preserved. The final connectivity check also reported three dangling blobs; no object cleanup was run.
- GitHub branch read-only comparison: remote branch matched local `f81823469ee54a9e579babaca88c9bccc8cdc172` (identical; ahead 0, behind 0). This supersedes the older `fb2d5cdd...` remote observation in the JS136 request.
- JS135 recovery bundle and independent copy both verified complete and had SHA-256 `945528F5104754CB1C91C5197A26D9E8814EAB3EB7056B253B330994EDF3E81B`.
- The previous SSH push failed with `Permission denied (publickey)`; credentials and Git configuration were not changed and SSH was not retried.
- JS136's source was built and exercised in a detached, separate directory at `E:\CodexArtifacts\guideXOSServer_NAVIGATOR_JAVASCRIPT\JS136\source-copy`, based on the verified JS135 commit. It is not a second branch.
- JS136 is committed locally. The GitHub update attempt and preserved bundle state are recorded in the final qualification update below; the remote is not advanced if the authenticated update is rejected.

The 42 protected fixture hashes match the saved JS135 manifest: 42 passed,
zero failed. The root `guideXOSServer.exe` and `.phase` were absent at the
starting checkpoint and were kept out of the primary repository. A debugger
run initially rewrote `desktop.json` because its process inherited the main
repository working directory. That generated file was saved outside Git for
evidence, then the root file was restored byte-for-byte from HEAD; its final
SHA-256 is `FA0169EADE90ACB21F8B41017B8E62914B0A64EAA3CB69447BDC42B200AD4081`.
The isolated worktree also contains its own generated desktop state.

## C1 — Crash reproduction

### Reproduction and identities

The JS135 production logs establish the failing behavior: one saved hosted
JS109 page run and one full Navigator aggregate run print their completion
summaries, then the app exits `0xC000041D`. The JS135 aggregate is 767/774.
The JS134 starting binary exits normally under the same saved hosted fixtures.
These historical logs do not establish a repeated pre-fix denominator, so no
pre-fix failure percentage is claimed. GDB independently reproduced the
underlying callback access violation once each on the JS134 control and JS135
candidate after debugger timing slowed shutdown.

| Image | Source identity | Size | SHA-256 |
|---|---|---:|---|
| JS134 control | `fb2d5cdd0ee6b0740e4a2f50ba47d84e6eb3a361` | 9,457,941 B | `DD90E56CAD8974ECD3C0132EA01D5D70775EB6B82C5BAC9BEEB180820BBE3AB1` |
| JS135 candidate | `f81823469ee54a9e579babaca88c9bccc8cdc172` | 9,457,941 B | `2CA1DD183D8FE6440DADA3DCBE35E93EB8C015EC7FAA608B88303775F5AA4072` |
| JS136 candidate | JS135 source plus lifecycle repair | 9,459,668 B | `84771A500A0C9A0A0331F3EE856DF3B2F5C1B9281DACAF1E74F1D5B954A6D735` |

The two historical control/candidate PE files differed at five bytes in PE
timestamp/checksum metadata only. Their `.text`, `.data`, `.rdata`, `.pdata`,
`.xdata`, `.idata`, `.tls`, `.reloc`, and debug sections matched. The
production-flag `runtime.cpp` object and preprocessed output were also
byte-identical in the prior JS135 comparison: object SHA-256
`30FFD98C02011C4706D3D705901F97F1BE8228B5AB6D5ADD737691185950CFB0`,
preprocessed SHA-256
`DE53B555AFBE7690DC139BC84D64B7C60CBADA4CD8FC50535255F50F64DFA12A`.
This supports ruling out a JavaScript object-code change as the cause; it does
not, by itself, prove all build inputs or runtime timing are identical.

Both production images were built through `build.bat` with the same GCC
15.2.0/C++17 project build path; the JS135 allocator diagnostics are gated to
qualification builds and were not enabled in the production image. The PE
`.idata` section also matched, so the imported-library table did not differ.
An independent per-object/link-order manifest for every translation unit was
not retained; that limit is recorded rather than inferred away from the
matching `runtime.cpp` object. The complete machine-code and data-section
comparison is the broader binary evidence.

The JS136 production build passed with GCC 15.2.0, C++17, the pinned STB v2.30
check, and pinned Mbed TLS 4.1.0 / TF-PSA-Crypto 1.1.0 profile (three existing
patches). Candidate build metadata and logs are under
`E:\CodexArtifacts\guideXOSServer_NAVIGATOR_JAVASCRIPT\JS136\production-build`.
The candidate was built and run in the detached snapshot, not the protected
repository root.

## C2 — Crash diagnosis

WinDbg/CDB was unavailable; `C:\mingw64\bin\gdb.exe` (GNU GDB 17.1 for
MinGW-W64 x86_64) was used for process-scoped first-chance debugging. The
JS135 candidate stopped on a SIGSEGV whose underlying Windows
exception was `0xC0000005` (`ACCESS_VIOLATION`), a
`READ_ACCESS_VIOLATION`, at
`0xffffffffffffffff` (`ExceptionInformation[0] = 0` for read and
`ExceptionInformation[1] = 0xffffffffffffffff` for the address). The fault
was in `guideXOSServer.exe`, GDB Thread 6 (compositor worker), at
`SystemFont::DrawTextScaled` instruction offset +121. The faulting function was
`gxos::gui::SystemFont::DrawTextScaled`, reached from
`Compositor::WndProc` through `USER32!CallWindowProcW` and the window message
dispatch path on the compositor thread. Concurrently, the main thread was in
the CRT static destructor for `gxos::gui`'s anonymous-namespace `s_merged`
object: `free -> __tcf_s_merged -> msvcrt!_initterm_e -> __tmainCRTStartup ->
mainCRTStartup`. GDB Thread 1 showed this teardown while Thread 6 was inside
`WndProc`. The process stack pointer at the stop was captured (`rsp=0x22f0e190`
in the detailed trace), but the thread reservation/bounds were not available
from this unguarded process run. Inspected values included freed-heap
`0xFEEE...` patterns. GDB provided function names and disassembly but no
source-line/PDB symbols. The hosted application surfaced this callback
failure as exit `0xC000041D` after logging `server exiting`.

GDB also reproduced the same callback access violation in the JS134 control
when debugging changed the shutdown timing. An ordinary, un-debugged JS134
baseline had exited normally. This makes the evidence consistent with a
pre-existing timing-sensitive lifetime race exposed by the JS135 workload,
not a JS135 JavaScript semantic or production `runtime.cpp` regression. The
inner exception is the read access violation; `0xC000041D` is the outer
user-callback termination status.

The JS109/JS110 contrast did not identify a particular JavaScript callback as
the cause. The captured stack contains compositor and Win32 message-dispatch
frames, not Navigator evaluator or HostAdapter frames; the fault happened
after shutdown started while main-thread CRT teardown was active. This
supports a timing/workload exposure in hosted shutdown rather than a JS109
semantic defect. No page fixture or supported JSON behavior was changed.

The source chain confirms the race:

1. `ProcessTable::spawn()` runs the service entry on a detached `std::thread`.
   It sets `finished` only after the entry returns and the process bookkeeping
   is complete.
2. The compositor pumps native window events, then consumes the `"bye"`
   message and returns from its service entry.
3. Before JS136, `Lifecycle::stopCompositor()` sent `"bye"`, waited once for
   2,000 ms but ignored a timeout, then erased the process-table record. That
   did not stop or join the detached thread.
4. Main-thread shutdown could proceed to CRT static destruction while the
   compositor still dispatched `WndProc` and used the global merged-font
   store.

The exact instruction was a read through invalid data in the font draw path;
the available evidence identifies the concurrent lifetime/teardown race but
does not prove which individual stale field produced the all-ones address.
No broad exception handler, crash suppression, or forced zero exit was added.

## C3 — Targeted repair

`Lifecycle::stopCompositor()` now resends the existing stop request after
each timed wait until `ProcessTable::wait()` reports that the detached service
entry has returned. It logs the worker exit code, removes the process record
only afterward, and lets shutdown continue only once the worker is finished.
This enforces the necessary lifetime ordering without changing the
compositor's stop message or JavaScript behavior. The process API has no safe
cancellation escalation or joinable-thread timeout; if the compositor never
returns, shutdown waits instead of advancing into teardown with a live
callback thread. That availability tradeoff is explicit and should be
revisited if ProcessTable gains a safe cancel-and-join contract.

The JS109 and JS110 hosted smoke scripts now require both app exit 0 and the
explicit `[lifecycle] compositor worker finished (exitCode=0)` marker. The
aggregate runner now captures and reports the actual child process exit code
and fails on a nonzero app exit, even if all checks have already printed.

To rebuild and run the checked-in smoke entry points from the isolated source
copy, use:

```powershell
Set-Location E:\CodexArtifacts\guideXOSServer_NAVIGATOR_JAVASCRIPT\JS136\source-copy
.\build.bat
pwsh -NoLogo -NoProfile -File .\scripts\smoke-navigator-javascript-js109-hosted.ps1
pwsh -NoLogo -NoProfile -File .\scripts\smoke-navigator-javascript-js110-hosted.ps1
pwsh -NoLogo -NoProfile -File .\scripts\smoke-navigator-hosted.ps1
```

The bounded 3-trial drivers preserved each command's stdout, stderr, exit, and
result JSON. Their entry scripts are `run-js109-trials.mjs`,
`run-js110-trials.mjs`, and `run-aggregate-trials.mjs` in the external
`JS136-readonly` directory; the aggregate driver also compares failure names
with the saved JS135 aggregate baseline. Each driver invokes PowerShell Core
with `-NoLogo -NoProfile -File` and enforces the 180–240 second per-run
timeout declared in that script.

## C4 — Hosted process exits

Fresh bounded post-fix evidence:

| Qualification | Trials | App exits | Additional result |
|---|---:|---:|---|
| Hosted JS109 page | 3 | 3 × 0 | Page pass and compositor-finished marker in every run |
| Hosted JS110 page | 3 | 3 × 0 | Smoke assertion and compositor-finished marker in every run |
| Hosted Navigator aggregate | 3 | 3 × 0 | Each reports 774 checks, 767 pass and the same seven baseline CSS failures; smoke wrapper exit is 1 for those checks |
| GDB shutdown observation | 1 | 0 | All worker threads exited; inferior exited normally; no access violation |

The debugger post-fix trace includes two retried stop requests, then
`Compositor service stopping`, `compositor worker finished (exitCode=0)`,
`phase -> Stopped`, `server exiting`, and `Inferior ... exited normally`.
The debugger run is corroborating timing evidence, not a substitute for the
six un-debugged hosted page trials and three aggregate app exits.

The aggregate's nonzero wrapper status is expected from the seven already
known CSS failures: phase 3C baselines/clipping/hit targets/focus; phase 3G
parser/containing-block diagnostics; phase 6A nested scrolling/fixed
descendant invariance; three phase 6B sticky/fixed checks; and phase 6C
sticky/fixed/clipping/flex/extent neutrality. All seven names match the JS135
baseline. The JS136 app process itself exits 0 in all three runs.

Exact smoke entry points, invoked with PowerShell Core from the detached
worktree, were:

```powershell
pwsh -NoLogo -NoProfile -File .\scripts\smoke-navigator-javascript-js109-hosted.ps1
pwsh -NoLogo -NoProfile -File .\scripts\smoke-navigator-javascript-js110-hosted.ps1
pwsh -NoLogo -NoProfile -File .\scripts\smoke-navigator-hosted.ps1
```

The bounded trial drivers and per-trial output are preserved outside Git in
`E:\CodexArtifacts\guideXOSServer_NAVIGATOR_JAVASCRIPT\JS136\hosted-js109-trials-isolated`,
`hosted-js110-trials-isolated`, and
`hosted-aggregate-trials-exitcodes`. The final JS110 3/3 rerun with the new
checked-in marker assertion is under `hosted-js110-trials-js136-marker`.
Initial harness setup errors and runs against a still-running fixture server
are separately preserved and were not counted; the reported JS109 3/3 are the
clean isolated reruns.

## C5 — Existing JavaScript parity

The focused native JS109/JS110 suite passes 86/86 and 28/28 with process exit
0. The fresh JS135 reentrant harness passes 40 checks across nine isolated
children, with every child exit 0. Fresh guarded-stack high-water for the
deep hosted serializer is 584,552 B, with 459,928 B observed margin on a 1 MiB
reservation and 7,799,976 B observed margin on an 8 MiB reservation. The
JS110 guarded baseline remains 237,208 B from JS135.

JS132 resource checks pass 27/27; JS133 reviver checks 116/116; JS133
callable integration 24/24; and JS134 guarded-stack lanes 33/33. Their
captured JS136 reruns all have process exit 0. The standalone JavaScript
qualifiers compiled the unchanged shared JavaScript sources from the primary
worktree; the production hosted binary and page trials used the detached
JS136 source copy. Only lifecycle, smoke-script, and documentation files
differ from starting HEAD. The JS134 guarded-stack rerun reports a 4 KiB verified guard,
14,856 B and 12,680 B high-water for its pipeline/parser paths, and a
185,272 B high-water with 339,016 B margin for the assignment stress path;
no overflow was induced. The selected AMD64 C++17 freestanding component was
also freshly audited: 438,685 B, SHA-256
`9390b42c85e89f6defb1e368ca400a19a3609db04c3add3b025f9d8701d2a64f`, zero
undefined symbols, and no prohibited imports/TLS/constructor sections.

The full checked-in JavaScript matrix passes **123/123 unique lanes**. Each
lane's recorded C++ build and test process exited 0: **246/246 direct child
exit codes verified**, zero failed or unqualified lanes. The runner's
per-lane `reportedAssertions` field was not reconciled into an aggregate count,
so no matrix assertion total is claimed. Batch JSON, generated compile
commands, per-lane stdout/stderr, and the rollup are under
`E:\CodexArtifacts\guideXOSServer_NAVIGATOR_JAVASCRIPT\JS136\complete-js-matrix`.

Exact batch commands (the first used the isolated snapshot; the remaining
three used the primary worktree, whose JavaScript source files are unchanged):

```powershell
# From E:\CodexArtifacts\guideXOSServer_NAVIGATOR_JAVASCRIPT\JS136\source-copy
node scripts\qualify-navigator-javascript-js134-matrix.mjs E:\CodexArtifacts\guideXOSServer_NAVIGATOR_JAVASCRIPT\JS136\complete-js-matrix

# From D:\dev\guideXOSServer_NAVIGATOR_JAVASCRIPT
node scripts\qualify-navigator-javascript-js134-matrix.mjs E:\CodexArtifacts\guideXOSServer_NAVIGATOR_JAVASCRIPT\JS136\complete-js-matrix 31 31
node scripts\qualify-navigator-javascript-js134-matrix.mjs E:\CodexArtifacts\guideXOSServer_NAVIGATOR_JAVASCRIPT\JS136\complete-js-matrix 62 31
node scripts\qualify-navigator-javascript-js134-matrix.mjs E:\CodexArtifacts\guideXOSServer_NAVIGATOR_JAVASCRIPT\JS136\complete-js-matrix 93 30
```

The direct runner translates the primary `g++` command from each checked-in
matrix script and launches the resulting executable; PowerShell-only
supplemental checks are not counted. `matrix-rollup.json` reconciles four
batch files with ranges 1–31, 32–62, 63–93, and 94–123. All four batches
passed (31, 31, 31, and 30 lanes).

## C6 — Hosted evaluator recursion inventory

The hosted `RuntimeContext::Evaluator::evalExpression()` recursively visits
AST children through unary, binary, logical, assignment, member, call,
object-literal, and array-literal evaluation. Parser
`maxExpressionNesting` limits recursive parser entry, but additive and
multiplicative grammar productions fold operators in loops and can create a
left-deep AST. That AST can therefore recurse deeply in hosted evaluation
without a corresponding native-stack admission check. Token, AST, execution
step, and active-call limits make inputs finite but do not establish a safe
native stack bound for this shape. Defaults include parser expression nesting
256, active call depth 64, and 100,000 execution steps; these are
logical/parser budgets, not native stack admission for every AST edge. Nested
function calls and hosted JSON callback dispatch also retain native
evaluator/callback frames. The JSON parser separately rejects nesting beyond
32; reviver traversal is iterative, while callbacks can reenter JSON through
the hosted dispatcher. Native and Host callback records use the hosted
invocation path; portable execution deliberately rejects those callback
kinds.

The shared portable execution core has a resumable expression/statement
machine for its qualified `run()` subset, but JS136 did not rewrite or claim
that the whole hosted evaluator uses it. Error paths unwind their active
frames; a source-derived combined upper bound is still unavailable. No stack
overflow was induced.

## C7 — HostAdapter callback composition

`HostAdapter` methods are synchronous and document that the externally owned
adapter must outlive its `RuntimeContext`; transient argument and source views
must not be retained. Reentrant calls default to fail closed, and each
adapter must opt specific method IDs into `allowsReentrantCall()`.
`NavigatorScriptHostAdapter` opts selected focus/blur/click/reset and bounded
DOM/selector methods into reentry. Event dispatch snapshots a bounded
propagation path and listener sets, validates generation and object identity
around callback execution, enters a RuntimeContext event-dispatch guard, then
calls listeners and inline handlers synchronously through
`invokeFunctionInSameRealm()`. Callback/listener counts and path depth are
bounded by configured adapter limits.

Native Win32 messages run through the compositor worker's `pumpEvents()` and
`WndProc`; Navigator page callbacks run through the Navigator runtime's
HostAdapter/event dispatch path. The captured fault was in the former, with no
active Navigator evaluator or HostAdapter frame. JS136 therefore fixed the
compositor lifecycle owner and did not change page callback behavior.

This supports deliberate same-realm synchronous reentry, including callbacks
that evaluate nested JSON, but does not establish a native-stack bound across
every host/event/JSON composition. Stale references are checked, listener
storage is snapshotted/revalidated, and unsupported reentry returns a runtime
error. Reentrant native Windows message pumping and all host method targets
were not exhaustively exercised in this phase. The debugger fault was in
compositor teardown after page/test completion; no evidence ties it to an
active JavaScript HostAdapter callback.

## C8 — Stack and memory accounting

JS135's guarded measurements remain observations, not universal bounds:

| Measure | Evidence |
|---|---:|
| Guard page | 4 KiB, verified by harness |
| JS110 guarded high-water | 237,208 B on 1 MiB stack |
| Deep hosted serializer high-water | 583,368 B historical JS135; 584,552 B fresh JS136 |
| Deep serializer observed margin | 461,112 B historical; 459,928 B fresh on 1 MiB |
| Maximum tested active JSON parses | 32 |
| Nested parse JSON-vector capacity | 12,498,176 B |
| Nested stringify JSON-vector capacity | 12,156,928 B |
| Largest tracked C++ `new` peak | 29,428,012 B |

The JSON vectors are operation-owned temporary capacities; the reported C++
`new` peak includes tracker header/alignment around MinGW CRT allocation
requests. It excludes direct C `malloc`, Windows/CRT internals not routed
through C++ `new`, mappings, thread stacks, and third-party DLL allocations.
Persistent AST/source/runtime strings, objects, arrays, functions, closures,
environments, execution state, and host-adapter state are not fully attributed
by owner or backing allocation. No whole-process memory closure is claimed.

Allocator-failure injection for JSON/HostAdapter allocation points was not
added: the existing injection harness is not scoped narrowly enough to prove
it cannot affect unrelated host machinery. Existing bad-allocation handling,
temporary cleanup, explicit `AllocationFailure`, and reentrant recovery tests
remain qualified only at their exercised points. Deterministic per-operation
failure injection is deferred to JS137.

## C9 — Selected freestanding parity

The selected portable AMD64 C++17 component remains unchanged and passed its
JS135 freestanding audit with zero undefined symbols. The JS135 hosted
allocation/vector diagnostics are test-only hosted instrumentation and are not
part of that freestanding object. This is not a whole `RuntimeContext` or
guest-kernel closure. No QEMU, QAC reservation, guideXOS guest JavaScript,
kernel stack/scheduler/security/filesystem changes, or guest stack-size
recommendation were made.

## C10 — Evidence integrity

The JS136 evidence tree is
`E:\CodexArtifacts\guideXOSServer_NAVIGATOR_JAVASCRIPT\JS136`; debugger
artifacts are isolated under `E:\CodexArtifacts\guideXOSServer_NAVIGATOR_JAVASCRIPT\JS136-readonly`.
The pre-fix JS109/aggregate logs and exact-source production comparisons are
under `E:\CodexArtifacts\guideXOSServer_NAVIGATOR_JAVASCRIPT\JS135\hosted-pages-exact`,
`hosted-aggregate-final-exact`, `hosted-aggregate-starthead-comparison`,
`runtime-preprocess-compare`, and `runtime-object-compare`. The JS135
baseline evidence and protected fixture manifest remain under the prior
JS135/JS133 artifact directories. Build IDs, executable hashes, raw hosted
logs, child exit values, and the GDB after-fix trace are retained outside Git.

## C11 — Guest boundary

No QEMU, QAC reservation, guest execution, kernel stack/scheduler/security/
filesystem changes, ELF-loader changes, public ISO creation, or guest
stack-size recommendation was made.

## Gate summary

| Gate | Result | Basis |
|---|---|---|
| C0 Repository safety | PASS, locally preserved | Starting branch/HEAD, object connectivity, matching remote checkpoint, JS135 bundles, protected fixtures, local JS136 commits, and complete independent bundles verified. GitHub remains at JS135 after a rejected non-force update. |
| C1 Crash reproduction | PASS, characterized | Historical JS109/aggregate failures; debugger reproduces underlying race in both control and candidate. Pre-fix un-debugged frequency has no complete denominator. |
| C2 Crash diagnosis | PASS | GDB captured AV at `SystemFont::DrawTextScaled` in compositor WndProc while main thread entered CRT static teardown. |
| C3 Targeted repair | PASS | Wait/retry until compositor entry completes; no exception suppression. Hosted smoke asserts completion marker. |
| C4 Hosted process exits | PASS | JS109 3/3 exit 0; JS110 3/3 exit 0; aggregate app 3/3 exit 0. Aggregate wrapper remains 1 only for seven known CSS checks. |
| C5 JavaScript parity | PASS | Focused suites and JS135 40/40 pass; the full matrix has 123/123 lanes and 246/246 build/test exits at 0. |
| C6 Evaluator recursion inventory | PASS, limitation documented | Left-deep hosted AST recursion is not stack-admitted. |
| C7 HostAdapter inventory | PASS, limitation documented | Synchronous guarded reentry and bounded listener/path storage described; complete stack composition not established. |
| C8 Memory accounting | PARTIAL, accurately scoped | JS135 vector and tracked-`new` figures retained; persistent/process allocations remain incomplete. |
| C9 Freestanding parity | PASS for selected component | Existing zero-undefined-symbol C++17 component remains unchanged. |
| C10 Evidence integrity | PASS | External raw logs, debugger evidence, hashes, clean trial selection, and protected manifests retained. |
| C11 Guest boundary | PASS | No guest/kernel claim or restricted activity was performed. |

## Recommended JS137 scope

1. Add a hosted evaluator stack-admission guard or move the remaining recursive
   AST evaluation path behind the resumable execution machine; test left-deep
   accepted expressions and error unwind on guarded stacks.
2. Exercise actual Navigator HostAdapter event entry, nested events, nested
   JSON, and callback cleanup together on bounded stacks; document which
   synchronous reentry is supported and cap any native callback composition.
3. Add operation-scoped deterministic JSON allocation-failure injection that
   cannot intercept compositor/UI allocation, then verify `AllocationFailure`,
   unwind, preserved completed side effects, and later reuse.
4. Attribute persistent RuntimeContext/host backing and reconcile selected
   allocation classes with process committed-memory measurements without
   claiming all-process closure.
5. Keep guest stack sizing gated on those call-chain bounds and independent
   kernel fault containment.

## Final qualification amendment

At completion, the local `NAVIGATOR_JAVASCRIPT_SUPPORT` branch contains the
JS136 fix and its documentation follow-up as two commits directly after
starting HEAD `f81823469ee54a9e579babaca88c9bccc8cdc172`. The GitHub branch
remains at `f81823469ee54a9e579babaca88c9bccc8cdc172`: the earlier SSH push
failed with `Permission denied (publickey)`, and one authenticated
non-force, expected-head GitHub ref update from `f818...` to the JS136 commit
was rejected with `UNPROCESSABLE: not_found: missing`. No credentials, Git
configuration, keys, or remote URLs were changed; the failed update was not
retried. A read-only comparison confirmed the remote remained at the JS135
checkpoint. Two complete independent recovery bundles containing the final
local history are stored under
`E:\CodexArtifacts\guideXOSServer_NAVIGATOR_JAVASCRIPT\JS136\recovery`; both
were verified and have matching SHA-256 values. The exact ending HEAD and
bundle checksums are included in the final completion report.
