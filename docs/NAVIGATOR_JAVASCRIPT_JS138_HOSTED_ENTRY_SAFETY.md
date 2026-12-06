# Navigator JavaScript JS138 — Hosted Entry Safety

**Outcome B — `JS138_HOSTED_ENTRY_SAFETY_PARTIAL`**<br>
**Qualification date:** 2026-12-05<br>
**Repository:** `D:\dev\guideXOSServer_NAVIGATOR_JAVASCRIPT`<br>
**Branch:** `NAVIGATOR_JAVASCRIPT_SUPPORT`<br>
**Starting HEAD:** `63ece53a500202c950b4a8b2d02001453273f4bb`
**Evidence root:** `E:\CodexArtifacts\guideXOSServer_NAVIGATOR_JAVASCRIPT\JS138`

JS138 establishes an explicit owner thread for the hosted Navigator JavaScript realm, rejects foreign-thread entry before mutable realm access, adds Windows stack-headroom admission to hosted evaluator frames, and preserves JS136 compositor teardown ordering. Supported Windows x64 GCC 15.2.0 paths pass focused and hosted tests. The result remains partial because combined HostAdapter/JSON callback chains, per-realm memory bytes, targeted JSON/HostAdapter allocation failures, and live `ProcessTable`/font-store delayed-worker teardown are not fully qualified. No guest execution is authorized.

## 1. Repository, remote, and protected evidence

Preflight began on the expected JS137 commit with a clean tracked worktree. The branch is `NAVIGATOR_JAVASCRIPT_SUPPORT`; the remote is `git@github.com:guideX/guideXOS-Server.git`. A read-only GitHub branch query matched the local starting HEAD, and Git object connectivity passed. JS136 and JS137 ancestry remained intact.

All **42/42** protected fixture files matched the saved size and SHA-256 manifest. The ignored `third_party/mbedtls/` checkout and prior JS136/JS137 recovery evidence were retained. At start there was no repository-root executable or `.phase` file. The final production candidate was moved to the external evidence root after hosted runs; the root executable and `.phase` are absent again. Aggregate-smoke state files were snapshotted and restored byte-for-byte; all four final SHA-256 values match their pre-run manifest. The ignored generated smoke fixtures were retained and match the protected fixture set.

GitHub reports collaborator permission `read` for the current account. No push was attempted. The remote branch remains at the starting SHA; after the local commit, two full independent bundles and a recovery summary are preserved under `JS138/recovery` with exact local and remote refs. The local branch is therefore not synchronized with GitHub, but the complete local history is recoverable without rewriting or force-pushing.

## 2. Runtime ownership map

Production has one static `RuntimeContext` and one static `NavigatorScriptHostAdapter`. `Navigator::Launch()` starts `Navigator::main()` through `ProcessTable::spawn`; that worker owns the Navigator event loop, document transitions, runtime, adapter, and synchronous JavaScript callbacks. The compositor owns native window rendering and sends GUI messages to Navigator. It does not own or directly execute the JavaScript runtime.

The hosted-only `HostedRuntimeEntryGate` binds its immutable owner token explicitly at the beginning of `Navigator::main()`, before runtime operations. A normal entry cannot claim an unset owner. A short mutex protects owner identity, shutdown state, and active-entry count; it is released before runtime or callback work, so supported same-thread synchronous reentry is not blocked by a callback-held lock.

`NavigatorRuntimeEntry` checks the gate at the start of realm reset, navigation/load, document-script execution, click/keyboard/focus/input/change/submit/reset dispatch, form and focus callbacks, toolbar/mouse/key handling, and JavaScript smoke accessors. Rejected entry logs either `RuntimeThreadOwnershipViolation` or `RuntimeShuttingDown` and returns before touching shared runtime/adapter state. Realm reset installs the hosted Windows stack-admission provider. The portable/freestanding runtime has no dependency on the Windows gate or Windows stack APIs.

Server-side hosted diagnostics used to call Navigator smoke methods from the server thread. JS138 submits those diagnostic bodies through a synchronous owner-task queue serviced by the Navigator event loop. This keeps completion synchronous to the caller while preserving runtime thread ownership. Normal GUI/event callbacks remain on the Navigator owner thread and are not silently converted to asynchronous execution.

On shutdown, lifecycle first requests compositor stop and waits for its confirmed completion. It then closes runtime entry and waits for already active entries to unwind. New callbacks are rejected after closure. The gate mutex is never held across user code; shutdown initiated reentrantly from an active owner entry is rejected to avoid self-deadlock.

### Ownership tests

The JS138 owner test verifies: entry before binding cannot claim the owner; the designated lifecycle call binds once; owner entry and same-thread nested entry succeed; a foreign-thread attempt while the owner scope is active is rejected before the test can access `RuntimeContext`; the realm value is unchanged; the owner can execute after rejection; shutdown closes admission and rejects later entry; shutdown waits while an entry remains active; and runtime storage is destroyed only after the active scope exits. Case 11 passes **13/13** checks. The tested cross-thread contract is rejection, not cross-thread runtime synchronization.

## 3. Byte-aware hosted stack admission

The shared runtime exposes an optional generic function-pointer provider. Hosted Navigator installs a Windows implementation; portable runtime clients leave it unset. During hosted evaluation, after the existing hard evaluator-depth check and before consuming the next node, both expression and statement entry check remaining stack headroom. The independent limits remain distinct: evaluator frames default to 128 (the hard ceiling), user call depth is 64, and event-dispatch depth is 16.

On Windows, the provider dynamically resolves `GetCurrentThreadStackLimits`, samples the current stack pointer, checks that it lies within the returned interval, and uses `VirtualQuery` to require committed memory from the expected stack allocation. It withholds one system page at the low boundary and admits the next evaluator frame only when **8 KiB** remains beyond that page. Missing query support, an invalid pointer, or unrecognized bounds fail closed as `HostedStackBoundsUnavailable`. Insufficient usable headroom returns `HostedStackBudgetExceeded`. The guard page is never touched.

The 8 KiB threshold is based on production-profile GCC `-fstack-usage` records: the representative evaluator → HostAdapter event → JavaScript callback chain contributes about 5.2 KiB of fixed frames; the remainder rounds up for alignment and unlisted wrapper frames. This is an evidence-based admission threshold for the qualified integration, not a universal maximum over every callback, compiler, ABI, or third-party frame. Checks occur at evaluator expression/statement entries; the outermost Navigator, GUI, CRT, and arbitrary host wrappers are not all individually measured or proven. Runtime logical depth remains a separate limit.

The real provider was exercised on a dedicated Windows x64 GCC 15.2.0 thread with a 1 MiB reservation and verified 4 KiB guard. `VirtualQuery` and `GetCurrentThreadStackLimits` admitted its shallow evaluator call. The injected provider separately proves low-budget and unavailable-bounds classifications, side-effect behavior, and recovery. Unsupported architectures/toolchains were not run; the conservative MSVC sampler and 32-bit paths are unqualified.

### Focused guarded-stack results

All three JS138 children used a 1 MiB reserved stack and verified guard, exited 0, and balanced tracked C++ allocations at process exit. No stack overflow was deliberately triggered.

| Case | Checks | Observed high-water | Observed margin | Tracked C++ `new` peak | Result |
|---|---:|---:|---:|---:|---|
| Injected stack budget and bounds errors | 6/6 | 17,424 B | 1,027,056 B | 3,434,999 B | Distinct errors; prior write remains; recovery succeeds |
| Owner thread and shutdown gate | 13/13 | 12,160 B | 1,032,320 B | 3,432,710 B | Reentry, foreign-thread rejection, shutdown wait, and recovery pass |
| Actual Windows bounds provider | 2/2 | 15,968 B | 1,028,512 B | 3,434,148 B | Real stack query and committed-allocation validation admit the call |

The JS137 report's carried observations were 86,728 B for left-deep evaluation, 83,096 B for nested statements, and 231,368 B for HostAdapter click reentry. A refreshed JS137 case run on the current source records 86,928 B, 82,784 B, and 230,944 B respectively. Both sets are retained as separate-run observations; neither is a universal stack bound. JS135's deepest hosted serializer observation remains 592,176 B.

## 4. Callback composition and error behavior

| Chain | JS138 evidence | Boundary |
|---|---|---|
| JavaScript → HostAdapter → JavaScript | JS137 click-listener reentry and nested `target.click()`; production gate permits same-thread nesting | Evaluator depth, 64 user calls, 16 event dispatches, and 8 KiB next-evaluator headroom are separate controls |
| JavaScript → `JSON.parse` → reviver → hosted function, including nested parse | JS135 reentrant JSON suite, **40/40** overall, retained and rerun in matrix | JSON traversal and call limits remain; not combined with an event callback in one test |
| JavaScript → `JSON.stringify` → `toJSON`, including nested stringify | JS135 reentrant JSON suite, **40/40** overall | Serializer scratch is operation-owned and unwinds; vector capacities are not total memory |
| JSON callback → HostAdapter event → nested JSON callback | Not exercised as one combined path | Native frame composition and simultaneous scratch are not closed |
| Foreign-thread entry during owner activity/shutdown | JS138 owner gate tests, **13/13** | Rejected before mutable runtime access; no unsynchronized `RuntimeContext` call is made |

Evaluator admission rejects before the next expression/statement node begins. The injected low-budget test completes a prior write, then observes stable `HostedStackBudgetExceeded`; it does not falsely report success or replay the operation. A later call in the same realm succeeds. A bounds-query failure has its own stable error and also permits later work after the test provider changes. Existing `HostedEvaluatorDepthExceeded` remains distinct.

## 5. Compositor shutdown and hosted lifecycle

`Lifecycle::stopCompositor()` uses `stopAndWaitForWorkerCompletion()`: it issues the stop request, waits for confirmed worker completion, retries after each timed wait, and returns the worker's exit code only after completion. A timeout is never treated as success. `Lifecycle::shutdown()` reaches hosted JS entry quiescence only after compositor completion.

The controlled delayed-worker test runs a simulated thread behind a release barrier through the same production wait/retry helper. Before release, the worker remains unfinished, stop requests are retried, and teardown eligibility remains false. After release, completion is observed, teardown eligibility becomes true, and the exit code is preserved. The immediately completed path sends one request and preserves its code. The test passes **7/7**, exits 0, and releases/joins its worker. This qualifies the helper contract; it does not run the real `ProcessTable`, font-store destructor, or native-window callback against that worker. That integration remains a JS139 item.

Fresh final-build hosted tests:

| Run | Application exit | Wrapper exit | Checks | Compositor marker |
|---|---:|---:|---|---|
| JS109 page | 0 | 0 | PASS | `[lifecycle] compositor worker finished (exitCode=0)` |
| JS110 page | 0 | 0 | PASS | `[lifecycle] compositor worker finished (exitCode=0)` |
| Navigator aggregate | 0 | 1 | 767/774; seven known CSS assertions fail | Present |

The aggregate failures exactly match the JS135 baseline: CSS phases 3C, 3G, 6A, three phase 6B checks, and 6C. Its wrapper exit 1 is the expected assertion result, not an application crash. The aggregate was bounded at 300 seconds and completed without timeout. Four changed state files were restored and rehashed after the run.

## 6. Memory attribution and allocation failures

JS135 scoped measurements remain the broad JSON evidence: 32 active nested parses; 12,498,176 B nested parse-vector capacity; 12,156,928 B nested stringify-vector capacity; and a 29,428,012 B tracked C++ `new` peak in the deepest serializer scenario. Capacities are not live payload totals and are not added to the global-new peak.

The JS138 guarded tests' tracked C++ `new` peaks appear above. The tracker observes C++ `new` blocks routed through the MinGW CRT and includes instrumentation-header/alignment overhead. It excludes direct `malloc/free`, Windows heap/runtime internals, mappings, stack reservation, and third-party DLL allocations. It does not isolate persistent bytes per `RuntimeContext` or attribute HostAdapter listener records separately. The entry gate and owner-task queue are not separately instrumented.

| Resource | Owner and current evidence | Remaining accounting gap |
|---|---|---|
| Source and AST | `RuntimeContext`/frontend; AST nodes capped at 16,384 | No per-realm current/peak byte counter |
| Strings, objects, arrays, functions, environments | Runtime pools and bounded counts; realm reset governs cleanup | Pool capacity and live payload are not reported as per-realm bytes |
| HostAdapter listeners and callback bookkeeping | Static Navigator adapter, rebound with document/runtime lifecycle | No separate byte attribution or targeted `bad_alloc` point |
| JSON parse/reviver scratch | Operation-owned vectors release on callback return/unwind; JS135 measured capacity | No new deterministic vector-allocation failure injection |
| Stringify/toJSON scratch | Operation-owned vectors/output release on unwind; JS135 measured capacity | No combined peak across GUI/JSON chains |
| External/untracked | Direct C allocation, Windows internals, mappings, stack reservation, third-party libraries | Outside C++ tracker and per-realm attribution |

Existing narrow array/property/Object.keys injected-allocation suites remain in the full matrix. JS138 adds no system-wide allocator override and no new targeted failure injection for JSON traversal vectors, HostAdapter bookkeeping, or persistent runtime-store growth. Admission/error paths do recover and continue in focused tests. Broader allocator containment remains partial.

## 7. Regression, build, and portability

| Qualification | Result |
|---|---|
| JS109 focused | 86/86 |
| JS110 focused | 28/28 |
| JS132 resources | 27/27 |
| JS133 shared reviver | 116/116 |
| JS133 callable integration | 24/24 |
| JS134 guarded stack | 33/33 |
| JS135 reentrant JSON | 40/40 |
| JS137 evaluator/HostAdapter guarded cases | 16/16 |
| JS138 stack/ownership cases | 21/21; all three child exits 0 |
| JS138 delayed compositor worker | 7/7; process exit 0 |
| Complete JavaScript matrix | 123/123 unique lanes; primary build and test child exits 0 |
| Complete PowerShell wrapper matrix | 123/123 unique scripts exit 0; two output-directory collisions passed on corrected targeted retry |
| Hosted JS109/JS110 pages | App and wrapper exit 0 for each |
| Hosted Navigator aggregate | App exit 0; 767/774 with exactly the seven JS135 baseline CSS failures |
| Production build | Exit 0; STB v2.30 verified; Mbed TLS 4.1.0, TF-PSA-Crypto 1.1.0, 3 pinned patches |
| AMD64 freestanding component | 438,685 B; SHA-256 `9390b42c85e89f6defb1e368ca400a19a3609db04c3add3b025f9d8701d2a64f`; zero undefined/prohibited symbols |

The final Windows production executable is **9,533,674 B**, SHA-256 `FC37B078DBE2A903B4DEA6C53C1060918C35F279A094D19C34AB829F6651EA7B`. It was built with MinGW x86_64 GCC 15.2.0, C++17, `-Wall -O2`; hosted JS109, JS110, and aggregate runs all reported this exact executable hash. The STB v2.30 SHA-256 is `1F8C1B6B408F26E3B20CBFBBD4758AFB3DC9B837FF1E17C258928F406148A87C`.

The selected freestanding audit covers portable lexer/parser/value/environment/object-storage and test anchors. It omits hosted `runtime.cpp`, Navigator, the Windows gate, and the Windows stack provider. It reports zero undefined and prohibited symbols. This confirms separation for the selected component, not whole-program guest qualification.

## 8. Completion gates

| Gate | Status | Result |
|---|---|---|
| T0 — Repository safety | PASS | Expected start, ancestry, connectivity, fixtures, prior recovery evidence, remote ref, and external storage verified. Remote is read-only; local bundles preserve final history. |
| T1 — Runtime thread ownership | PASS | Navigator worker is explicit static-realm owner; owner-task queue handles server diagnostics. |
| T2 — Cross-thread rejection | PASS | Gate rejects before mutable access; realm unchanged; owner continues; shutdown waits for active scopes. |
| T3 — Byte-aware stack admission | PASS for Windows x64 GCC 15.2.0 | OS bounds, committed-region validation, one-page reserve, 8 KiB headroom, distinct fail-closed errors. Other toolchains and outer wrapper maxima remain unqualified. |
| T4 — Mixed callback qualification | PARTIAL | HostAdapter reentry and JSON paths pass separately; combined event/HostAdapter/JSON composition is untested. |
| T5 — Guarded-stack evidence | PASS for tested paths | Representative paths pass with verified guards and measured high-waters; no overflow was induced. |
| T6 — Compositor delayed-worker test | PASS for production helper contract | Barrier proves retries and no teardown eligibility before completion; real `ProcessTable`/font-store integration remains untested. |
| T7 — JS136 lifecycle preservation | PASS | Final JS109/JS110 and aggregate apps exit 0 with compositor completion markers. Aggregate wrapper 1 reflects baseline assertions. |
| T8 — Memory attribution | PARTIAL | Scoped JSON capacities and tracker are reconciled; no per-realm/HostAdapter byte ledger or process-private-byte attribution. |
| T9 — Allocation-failure containment | PARTIAL | Existing narrow injection lanes pass; JSON vector/HostAdapter bookkeeping/persistent-store failure points were not added. |
| T10 — Hosted regression parity | PASS | Focused suites, 123-lane matrix, all PowerShell wrappers, hosted pages, and baseline aggregate meet qualified criteria. |
| T11 — Freestanding parity | PASS | Selected AMD64 C++17 component has zero undefined and prohibited symbols. |
| T12 — Guest boundary | PASS | No QEMU, QAC, guest execution, kernel, scheduler, privilege, fault, loader, filesystem, or release-image work was performed. |

## 9. Remaining limits and JS139

The 8 KiB threshold is grounded in measured GCC 15.2.0 frames but does not prove every complete native stack path. `GetCurrentThreadStackLimits` is resolved dynamically; if the API or bounds are unavailable, evaluator execution fails closed. The mixed event + JSON callback stack, non-GCC Windows compilers, other architectures, and every external callback source still need qualification. No guest stack sizing or kernel-thread safety conclusion follows from these hosted tests.

Recommended JS139 work:

1. Exercise one combined production callback chain: DOM event → HostAdapter → nested JSON reviver or `toJSON` → nested host callback, including error unwind, visible side effects, and guarded-stack high-water.
2. Add isolated deterministic allocation-failure points for JSON temporary vectors, HostAdapter listener/bookkeeping growth, and persistent runtime-store growth; verify classification, cleanup, and same-realm recovery.
3. Add per-realm current/peak bytes for source/AST, strings, objects, functions/environments, and HostAdapter records without double-counting shared backing.
4. Connect the delayed-worker seam to `ProcessTable` and the real compositor/font-store teardown boundary; prove no callback occurs after resource destruction.
5. Qualify stack bounds and minimum supported headroom for every hosted compiler/architecture and inspect all outer GUI/CRT wrapper frames. Keep platform APIs outside portable sources.
6. Re-run protected fixtures, full hosted matrix, production build, freestanding closure, and recovery checks. Keep guest readiness separate.

No JavaScript language feature was added. No QEMU, QAC, guest execution, kernel changes, or release packaging occurred.
