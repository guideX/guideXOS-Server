# Navigator JavaScript JS137 — Hosted Evaluator Safety

**Outcome: `JS137_HOSTED_EVALUATOR_SAFETY_PARTIAL`**
**Qualification date:** 2026-12-05
**Evidence root:** `E:\CodexArtifacts\guideXOSServer_NAVIGATOR_JAVASCRIPT\JS137`

JS137 adds a shared hosted evaluator-frame admission counter and qualifies a left-deep expression boundary, nested statement exhaustion, and synchronous Navigator HostAdapter reentry. The qualified hosted cases fail with `HostedEvaluatorDepthExceeded`, preserve completed side effects, unwind their counters, and permit subsequent work in the same realm.

The result remains partial. The counter bounds logical evaluator frames, while a complete byte-based bound across every production callback entry and owning thread is not established. Whole-hosted memory attribution and broad allocator-failure injection also remain incomplete. No guest execution is authorized by this report.

## 1. Git, repository, and protected evidence

The preflight started on branch `NAVIGATOR_JAVASCRIPT_SUPPORT` at `0db8748df7a74c1364fa9ac1b511d63d294eda83`. The worktree was clean. `origin` identified `guideX/guideXOS-Server`; its public HTTPS branch ref matched the starting commit, with no local/remote divergence. Connectivity-only `git fsck` passed. The SSH endpoint did not authenticate, so no push was attempted during preflight.

The protected fixture manifest verified **42/42** files by size and SHA-256 against the saved JS133 fixture set. No `.exe`, `.elf`, `.bin`, or `.com` executable was present in the repository root; `.phase` was absent. The four JS136 recovery bundles remained present with their recorded sizes and hashes. Generated binaries, compile outputs, test logs, and reports for JS137 were written under the external evidence root above. Existing JS136 crash and shutdown evidence was left intact.

The corrected fixture and recovery comparison is recorded in `preflight.json`. The artifact destination passed a write/read probe before qualification began.

At completion, the local branch contained the JS137 source and report commits while GitHub remained at the starting commit. A non-mutating HTTPS push dry run authenticated as `guideX224` but GitHub returned HTTP 403 (`Permission to guideX/guideXOS-Server.git denied`). No normal push or second authentication route was attempted. Two full, verified JS137 bundle copies are preserved in `JS137\recovery`; `recovery-summary.json` records their exact hashes and the local/remote refs.

## 2. JS136 compositor shutdown preservation

`Lifecycle::stopCompositor()` still sends the existing stop request and retries it after each timed wait until `ProcessTable::wait()` reports that the worker has returned. Only then does it remove the process record and allow shutdown to continue. The timed wait is not treated as proof of termination, and no exception is suppressed. The lifecycle source was not changed in JS137.

The production executable built from the isolated JS137 source snapshot was 9,461,316 bytes with SHA-256 `E6909871C7798A7092AD224B980F3C37228856E244860C3327D1E6EF1DFE5B2F`. Fresh hosted runs showed:

| Hosted run | Trials | App exit | Wrapper exit | Checks | Shutdown marker |
|---|---:|---:|---:|---:|---|
| JS109 page | 3 | 3 × 0 | 3 × 0 | Page smoke passed | 3/3 |
| JS110 page | 3 | 3 × 0 | 3 × 0 | Page smoke passed | 3/3 |
| Navigator aggregate | 3 | 3 × 0 | 3 × 1 | 774 each; 767 passed, 7 failed | 3/3 |

Each aggregate run reported exactly the same seven JS135 baseline CSS failures: phases 3C, 3G, 6A, three phase 6B checks, and 6C. The saved trial driver confirmed that every failure name matched JS135. The aggregate wrapper exit of 1 is the expected assertion result; the application itself exited 0 each time and printed `[lifecycle] compositor worker finished (exitCode=0)`.

The trial drivers bound a nonterminating run externally (240 seconds for JS109/JS110 and 180 seconds for aggregate). They did not inject a compositor worker that refuses to terminate. The application shutdown path itself still waits without an arbitrary stop timeout because ProcessTable has no safe cancel-and-join contract. That failure mode is not directly qualified here.

## 3. Hosted evaluator recursion inventory

`RuntimeContext::execute()` first tries the portable resumable executor for ASTs it supports. Unsupported hosted features and direct same-realm function calls use `RuntimeContext::Evaluator`. The portable executor uses explicit frame storage (`maxAstDepth` 256 and a bounded call-frame pool); that architecture does not bound the hosted evaluator's native recursion.

| Recursive path | Source relationship and triggering shape | Existing bound before JS137 | JS-visible effects and result |
|---|---|---|---|
| Binary, logical, conditional, and unary expressions | `evalExpression()` dispatches into helpers such as `evalBinary()`, which recursively evaluate child AST nodes. A left-associated binary chain makes the left child recursively deep even though parsing consumed the operators in a loop. Logical and conditional helpers evaluate only the selected operands/branch. | Parser expression recursion is limited, but a left-deep AST can contain up to the AST-node limit (16,384). No hosted evaluator-frame admission existed. | Operations run in language order. A later admission failure preserves earlier completed writes/calls and is returned as a runtime failure. |
| Assignment and update | `evalExpression()` descends into the target/computed property and right-hand expression before completing the update/write. | Same parser/AST limits; no hosted evaluator-frame budget. | Already completed earlier statements remain visible. The failed operation is not replayed. |
| Property/member access | Object and computed-property expressions are evaluated recursively; host property/method resolution then enters the adapter. | Host operation and user-call limits exist, but did not count the evaluator's native frames. | A HostAdapter failure propagates through the existing runtime error path. This report does not claim JavaScript accessor/getter semantics beyond operations implemented by the host. |
| Calls and nested arguments | `evalCall()` evaluates its callee and each argument, then `invokeFunction()` dispatches native, host, or user functions. User functions execute a statement list and can call back into another evaluator entry. | `maxCallDepth` defaults to 64; it bounded user-call count, not expression/statement recursion. | Call and host errors return failure; prior mutations are retained. |
| Statements and blocks | `executeStatement()` recursively enters block children and `if`/loop bodies through `executeStatementList()`. Nested control-flow syntax grows native frames; repeated loop iterations reuse a bounded syntactic path. | Parser block nesting defaults to 128 and parser recursion to 256; no shared hosted evaluator-frame admission existed. | A statement-prefix mutation survives a later depth error. |
| JSON reviver callbacks | Hosted `parseJson()` calls the shared JSON reviver, which invokes user functions. A reviver can call nested hosted functions or nested JSON operations in the same realm. | JSON traversal depth and call depth are separately bounded; the combined hosted evaluator/JSON callback stack was not admitted as one budget. | Callback errors return through JSON and evaluator failure paths. The JS135 suite exercises nested parse, reviver, error, and recovery cases. |
| JSON `toJSON` callbacks | Hosted `stringifyJsonHostedCallbacks()` calls `toJSON`, which can enter hosted functions and additional runtime operations. | JSON nesting and call depth are bounded independently; no cross-operation native stack budget existed. | Stringification returns failure on callback/runtime errors; no false success is reported by tested cases. |
| Host-native and HostAdapter callbacks | `invokeFunction()` enters `RuntimeContext::invokeHostMethod()`. The adapter validates the call, then executes `callWithRuntime()` synchronously. Event listeners and selector collection callbacks can invoke JavaScript while the outer host call is still active. | Adapter `allowsReentrantCall()` plus runtime event/call limits existed, but nested evaluator instances did not share an expression/statement-depth admission counter. | JS137 verifies bounded synchronous event reentry and same-realm recovery. |

Parser policy/hoisting recursion is governed by parser nesting and block limits; global binding preflight uses iterative traversal. Neither the parser's syntax budget nor the AST-node limit serves as a runtime stack budget. The portable core remains iterative and was not modified to duplicate hosted evaluation.

## 4. Admission mechanism and semantics

`RuntimeContext` now owns `activeHostedEvaluatorDepth_`, shared by every `Evaluator` instance using that context. Both `evalExpression()` and `executeStatement()`:

1. Validate the AST node.
2. Clamp the caller's configured limit to the implementation ceiling of 128.
3. Fail with `RuntimeErrorCode::HostedEvaluatorDepthExceeded` before consuming the next execution step when the active count is at the limit.
4. Use a noncopyable scoped counter so every normal return and error unwind restores the active count.

`RuntimeLimits::maxHostedEvaluatorDepth` defaults to 128. Callers can lower it but cannot raise the hard ceiling. The count covers both expression and statement evaluator frames and remains active across synchronous callbacks that create another evaluator on the same `RuntimeContext`. Existing call depth (64), parser expression nesting (256), block nesting (128), execution-step limits, and event-dispatch depth (16) remain separate limits.

This is a logical recursion admission limit, not a native stack byte probe. The implementation does not evaluate expressions in advance to predict side effects, does not replay a partially executed expression, and does not return success after exhaustion. A prior `sideEffects = sideEffects + 1` mutation and a prior statement-prefix mutation are both asserted visible after rejection. The same realm accepts later work after RAII unwinds the active count.

The default 128 ceiling is a conservative initial hosted cap, below the 16,384-node AST limit and existing 64 user-call limit. Its byte safety is not claimed for every mixed host/JSON/GUI callback chain. Callers with a smaller stack can choose a lower value; JS138 still needs a source-grounded stack contract tied to each production thread entry.

## 5. Source-derived stack model

The three relevant translation units were compiled with the production MinGW GCC 15.2.0 target and optimization profile (`-std=c++17 -Wall -O2`), adding `-fstack-usage`. The external `*.su` files record fixed per-function frames:

| Function | Static frame |
|---|---:|
| `Evaluator::evalExpression` | 368 B |
| `Evaluator::evalBinary` | 224 B |
| `Evaluator::evalCall` | 400 B |
| `Evaluator::invokeFunction` | 672 B |
| `Evaluator::executeStatement` | 368 B |
| `Evaluator::executeStatementList` | 160 B |
| `RuntimeContext::invokeHostMethod` | 608 B |
| Hosted `Evaluator::parseJson` | 1,312 B |
| `revivePortableJson` | 672 B |
| `Evaluator::stringifyJson` | 1,520 B |
| `stringifyJsonHostedCallbacks` | 848 B |
| `NavigatorScriptHostAdapter::callWithRuntime` | 288 B |
| `NavigatorScriptHostAdapter::dispatchClick` | 176 B |
| `NavigatorScriptHostAdapter::dispatchEvent` | 2,416 B |
| `Navigator::dispatchJavaScriptClick` | 144 B |

For one left-deep binary step, the direct `evalExpression` plus `evalBinary` frame contribution is 592 B. At 128 such active levels that pair contributes about 75.8 KiB before the caller, statement, host, error, and platform frames. This is an illustrative depth-dependent component, not a complete maximum. JSON and HostAdapter callbacks add indirect frames while the earlier evaluator frames remain live. `dispatchEvent()` alone has a 2,416-byte static frame; the click path also passes through runtime host invocation, callback entry, and a nested evaluator.

Unknown or incomplete contributions include the actual production thread's reserved/committed stack, outer GUI/message-loop frames, Windows/CRT and third-party frames, callbacks not exercised by the harness, and cross-thread entry. The `.su` files do not compose those frames automatically. Error unwinding is RAII-safe for the new counter; the complete native stack during every exception/error cleanup path was not exhaustively measured.

## 6. HostAdapter entry, ownership, and reentry inventory

`Navigator` stores one static `RuntimeContext` and `NavigatorScriptHostAdapter`. Its JavaScript event entry methods dispatch click, keyboard, focus, input, change, submit, and reset events through that runtime/adapter. The adapter stores listener identities, snapshots dispatch records before entering user code, validates current document/generation handles, and holds only bounded serial paths rather than native pointers during event dispatch. The click propagation path is bounded to 32 DOM serials plus one document entry. Activation/reset nesting and runtime event-dispatch nesting are each capped at 16.

`allowsReentrantCall()` explicitly permits selected focus/blur/click/reset, selector/query, attribute, and selector-collection operations. `forEach`/`some`/`every` invoke JavaScript callbacks synchronously. Event dispatch invokes listeners through the same runtime and realm. Runtime host calls separately enforce the 64-call budget and reject disallowed nested host operations with `HostReentryUnsupported`.

The JS137 callback test runs `NavigatorScriptExecutionHarness::dispatchClick()` on one owning test thread. A click listener calls `target.setAttribute()` synchronously; another listener calls `target.click()` recursively. The test proves that nested `Evaluator` instances share the same `RuntimeContext` budget. Production `RuntimeContext` and adapter state have no thread-affinity assertion or general synchronization contract in this change. The complete caller-thread set for GUI, window/message, shutdown, or external callbacks is not established here; cross-thread access to the shared runtime is unqualified. No separate asynchronous window/message JavaScript entry or shutdown-time JavaScript callback was exercised.

| Reentry form | JS137 status | Bounds and remaining scope |
|---|---|---|
| JavaScript → HostAdapter → JavaScript | Exercised | Shared evaluator limit; existing 64-call, 16-event, and adapter limits. Guarded callback high-water: 231,368 B. |
| JavaScript → `JSON.parse` → reviver → hosted function | Carried and regression-tested | JS135 nested-parse/reviver suite; 64 user calls and 128 evaluator frames. Not every combination with GUI callbacks was tested. |
| JavaScript → `JSON.stringify` → `toJSON` | Carried and regression-tested | JS135 nested-stringify suite. The serializer's 1 MiB observed high-water remains a sample, not a proof. |
| HostAdapter → JavaScript → HostAdapter | Exercised | Event listener calls `target.setAttribute()` and nested `target.click()`; depth failure preserves visible callback work and the realm recovers. |
| Multiple active contexts or cross-thread callback | Not qualified | No locking/thread ownership assertion; treat as unsupported until JS138 defines and tests the contract. |

## 7. Guarded-stack and resource-exhaustion results

The hosted-stack harness reserved 1 MiB and verified a 4 KiB guard page. No uncontrolled native-stack overflow was attempted.

| Case | Input and boundary | Checks | High-water | Usable margin after guard | Result |
|---|---|---:|---:|---:|---|
| 7 — left-deep expression | 126 additions at the admitted boundary; the next longer chain exceeds the combined evaluator-frame budget | 5/5 | 86,728 B | 957,752 B | Boundary returns 127; longer call reports `HostedEvaluatorDepthExceeded`; earlier mutation and subsequent `recover()` call pass |
| 8 — nested statements | 136 nested `if(true)` statements | 4/4 | 83,096 B | 961,384 B | Explicit depth error; statement-prefix mutation remains visible; next function succeeds |
| 9 — HostAdapter reentry | Actual nested click callback with configured cap 12 | 7/7 | 231,368 B | 813,112 B | Reentry stops with explicit error, visible click count is bounded, and same realm recovers |
| Existing deep hosted serializer | JS135 case 6, retested on this source | 5/5 | 591,320 B | 453,160 B | Pass on 1 MiB; 590,920 B on 8 MiB with 7,793,592 B observed margin |

Each case-7/8/9 process exited 0 and its tracked C++ allocation count balanced at process exit. An initial case-8 test input used only 68 nested `if` statements and did not reach the combined expression/statement budget. That harness input was corrected to 136; the preserved retry passed 4/4. The first attempt is not counted as a runtime pass or failure.

The prior JS134 right-associative assignment stress remains relevant: 66 operators parsed and executed on a 524,288-byte stack with a 4 KiB guard, the 67th returned `ParserStackBudgetExceeded`, and recovery succeeded. That parser limit is distinct from JS137 hosted evaluator admission.

## 8. Persistent memory attribution and allocator failures

JS137 did not expand byte instrumentation. The following historical JS135 figures remain scoped measurements or capacity calculations, not whole-process JavaScript memory:

| Resource | Recorded value | Meaning and owner |
|---|---:|---|
| Active nested parses | 32 | Tested simultaneous hosted parse/reviver depth; JSON operation scratch belongs to active parse frames and releases on callback return/unwind. |
| Nested parse vector capacity | 12,498,176 B | Sum of the measured JS135 operation-owned vector capacities for that scenario; capacity, not live payload. |
| Nested stringify vector capacity | 12,156,928 B | Sum of the measured JS135 operation-owned vector capacities for that scenario; capacity, not output size. |
| Tracked C++ `new` peak | 29,428,012 B | Instrumented process peak in the deep serializer case; not an exact JavaScript-only or committed-memory total. |
| C++ allocations at test exit | 3,210 alloc / 3,210 free; 0 B current | Cleanup evidence for the deep serializer test process. |

JS134 also recorded 390,568 B of explicit temporary vector capacity per active nested `JSON.parse` reviver frame at default limits. The source-derived outer parse plus 64 nested user calls can retain 65 active parse frames, or 25,386,920 B of these vector capacities in that scenario. This is not a heap or private-bytes measurement. The portable caller-backed payload snapshot was 312,281 B against 8,484,928 B configured and 8,536,064 B committed backing.

| Category | Current accounting and cleanup point |
|---|---|
| Source and AST | Runtime/frontend own retained source and AST storage; parser limits bound AST nodes at 16,384, but per-realm allocated/retained byte attribution is not reported by the JS137 runtime. |
| Runtime strings | Runtime limits constrain string count/length/aggregate bytes; C++ `new` test tracking sees many allocations but does not attribute bytes to individual realm strings. |
| Objects and Arrays | Runtime object/property/array pools expose counts and high-water diagnostics, not full per-record bytes. Construction rollback and realm reset govern cleanup. |
| Functions, closures, environments | Function/environment/binding capacities are bounded; closure environments remain live while referenced. Pool capacities are not the same as live payload. |
| Hosted evaluator and errors | Evaluator recursion uses native stack; the new counter itself allocates no per-frame heap record. Error state is stored in the runtime result. |
| HostAdapter callbacks and DOM | Adapter owns listener records and document-generation handles; `guide_web` owns DOM state. Test-wide C++ tracking can observe allocations but does not assign them to JavaScript vs. host state. |
| JSON parse/reviver and serialization | Operation-owned vectors and output strings release when the operation/callback unwinds; nested callbacks can keep outer operation storage live. Capacities are not summed with the global `new` peak. |
| External/untracked | Direct `malloc/free`, Windows heap/runtime internals, thread stack reservation, mappings, and third-party DLL allocations are outside the JS135 tracker. No process private-bytes result is treated as JavaScript-owned memory. |

The compile-time `GXOS_JAVASCRIPT_TEST_FAILURE_INJECTION` seams already cover selected array creation/slot insertion, `Object.keys` scratch/string/element insertion, and property insertion failures in the JS88–JS92 tests. Those lanes passed in the complete matrix. JS137 adds no global allocator override and no targeted `bad_alloc` injection for JSON traversal vectors or HostAdapter callback bookkeeping. E9 is therefore partial; the narrower evaluator-depth failure and recovery cases are fully exercised.

## 9. Regression and portability qualification

| Qualification | Result |
|---|---|
| JS109 focused | 86/86, strict compile, exit 0 |
| JS110 focused | 28/28, strict compile, exit 0 |
| JS132 resource closure | 27/27, exit 0 |
| JS133 shared reviver | 116/116, exit 0 |
| JS133 callable integration | 24/24, exit 0 |
| JS134 guarded stack | 33/33; parser/assignment boundaries and recovery pass |
| JS135 reentrant suite | 40/40; all nine child runs exit 0 |
| JS137 evaluator/HostAdapter cases | 16/16 across three isolated guarded-stack children |
| Complete JavaScript matrix | 123/123 unique lanes; 123/123 build exits and 123/123 test exits are zero |
| Production build | Pass, isolated `build.bat`; pinned dependency checks included |
| STB image profile | Pass, v2.30 SHA-256 `1F8C1B6B408F26E3B20CBFBBD4758AFB3DC9B837FF1E17C258928F406148A87C` |
| Mbed TLS / TF-PSA-Crypto profile | Pass, Mbed TLS 4.1.0, TF-PSA-Crypto 1.1.0, 3 pinned patches |
| AMD64 freestanding component | Pass; 438,685 bytes, SHA-256 `9390b42c85e89f6defb1e368ca400a19a3609db04c3add3b025f9d8701d2a64f`; zero undefined/prohibited symbols |

The freestanding component remains the selected portable lexer/parser/runtime-core set. The shared JS137 hosted admission guard is not a portable executor stack proof; no hosted memory instrumentation was added to that component.

## 10. Completion gates

| Gate | Status | Evidence or remaining gap |
|---|---|---|
| E0 — Repository safety | Partial | Preflight and recovery checks passed, but remote write access was denied and the local branch remains ahead of the unchanged remote. The full local history is preserved in two verified bundles. |
| E1 — JS136 lifecycle preservation | Partial | Three fresh normal exits each for JS109, JS110, and aggregate, with worker-finished markers. A deliberately nonterminating worker was not injectable; app shutdown remains an unbounded wait by design. |
| E2 — Evaluator recursion analysis | Pass | Recursive expression, statement, call, JSON, and HostAdapter edges are listed above with parser/call/host limits distinguished. |
| E3 — Evaluator safety mechanism | Partial | Shared 128-frame hard ceiling, lowerable per runtime, explicit error, RAII unwind, side-effect and recovery tests. No universal byte-derived cap for all owning thread stacks. |
| E4 — HostAdapter reentry inventory | Partial | DOM click and selector callbacks plus production entry methods and limits are traced. Full thread ownership, external/window/message, and shutdown callback matrix remains incomplete. |
| E5 — Reentrant stack composition | Partial | Exact O2 compiler frame records and guarded same-thread callback samples exist; mixed paths, external callers, and cross-thread ownership are not completely composed. |
| E6 — Guarded-stack testing | Pass for qualified paths | Left-deep, nested statement, HostAdapter reentry, serializer, parser, and assignment cases pass with verified 4 KiB guards; no overflow was provoked. |
| E7 — Resource exhaustion | Pass for evaluator admission | Explicit over-budget error, visible prior writes, bounded callback work, and subsequent same-realm success pass. Broader allocation failures are limited to existing narrow seams. |
| E8 — Memory attribution | Partial | Historical capacities and global-new scope are reconciled; runtime/realm, host, external, and process committed bytes are not fully attributable. |
| E9 — Allocator-failure testing | Partial | Existing targeted injected seams pass; JSON vector and HostAdapter bookkeeping `bad_alloc` injection was not added. |
| E10 — Hosted parity | Pass | Focused suites and 123-lane matrix pass. JS109/110 app exits 3/3 each; aggregate app exit 3/3 with the same seven CSS baseline failures. |
| E11 — Freestanding parity | Pass | Selected AMD64 C++17 component has zero undefined and prohibited symbols. |
| E12 — Guest boundary | Pass | No QEMU, QAC, guest execution, kernel stack, scheduling, isolation, fault-recovery, filesystem, loader, or release-image changes were made. |

## 11. Remaining requirements and JS138 scope

JS137 does not establish guest stack safety or kernel isolation. Before guest integration, JS138 should:

1. Define stack ownership and minimum usable stack for every production hosted entry thread, then derive or enforce a byte-aware budget over the measured recursive frames.
2. Add thread-affinity enforcement or a deliberate synchronization/dispatch contract for `Navigator`'s static runtime and adapter.
3. Qualify mixed HostAdapter, nested event, nested JSON reviver, `toJSON`, and error-unwind combinations at their actual production entry points.
4. Add a safe lifecycle test seam for a worker that refuses to return, without treating timeout expiry as termination.
5. Extend allocation attribution only where ownership is reliable, and add focused failure injection for JSON traversal and HostAdapter scratch/bookkeeping allocations.
6. Re-run the production build, full hosted matrix, freestanding closure audit, and protected fixture checks on the resulting source.

The candidate is suitable for continued hosted qualification, not for guideXOS guest execution. Guest readiness remains a separate qualification target requiring its own protected stack, ownership, memory-failure, and kernel-boundary evidence.
