# Navigator JavaScript JS135 — Reentrant resource closure

## Result

**Outcome B — `JS135_REENTRANT_RESOURCE_PARTIAL`.** The final runtime retains JS134 JSON allocation and fallback behavior; JS135 adds compile-time-only allocation and capacity diagnostics plus focused qualification fixtures. The focused nested parse/reviver/serializer cases pass on dedicated guarded stacks, their C++ `new` peaks are measured, and JS135 corrects the JS134 active-parse assumption. Source-sizing and broader scratch-release changes were tested and reverted after modified production candidates ended abnormally after the aggregate log. The exact-source build, matrix, focused regressions, guarded-stack tests, and selected AMD64 freestanding audit pass. The final hosted JS109 page and aggregate app exit abnormally despite the final `runtime.cpp` production object matching starting HEAD; this discrepancy remains unresolved and prevents hosted parity.

A complete hosted stack contract is still unavailable. In particular, the hosted evaluator recursively evaluates ASTs; additive and multiplicative parser productions build left-deep ASTs iteratively, so `maxExpressionNesting` does not bound the evaluator’s native recursion for those expressions. The hosted Navigator HostAdapter can also synchronously call JavaScript and was not included in the guarded stack composition cases. The memory ledger measures JSON vectors and global C++ `new` requests, but does not attribute all persistent/execution records or direct C/Windows/third-party allocations. JS135 therefore does not recommend a guest stack size or authorize guest execution.

No QEMU, QAC, guest execution, kernel modification, or release packaging was performed.

## Repository and preservation

- Repository: `D:\dev\guideXOSServer_NAVIGATOR_JAVASCRIPT`
- Branch: `NAVIGATOR_JAVASCRIPT_SUPPORT`
- Starting HEAD: `fb2d5cdd0ee6b0740e4a2f50ba47d84e6eb3a361`
- JS133 and JS134 are ancestors of the starting commit; object connectivity check passed. Two dangling blobs were present, with no connectivity errors; no Git object was removed.
- The starting worktree had no tracked or untracked changes. Existing ignored `third_party/mbedtls` was preserved.
- The hosted aggregate and production candidate were run, where applicable, from a fresh checkout under `E:\CodexArtifacts\guideXOSServer_NAVIGATOR_JAVASCRIPT\JS135\production-copy`; no build candidate was written to the primary repository root.
- JS132’s protected fixture manifest still verifies all 42 fixtures. The primary root executable, `.phase`, and `navigator-smoke\generated` remain absent. Existing JS132–JS134 reports and recovery bundles were preserved.
- The GitHub branch was independently observed at the starting HEAD during preflight. The configured SSH read rejected the available key and anonymous HTTPS required credentials. Final synchronization and push status are recorded after commit in the evidence log; no force push or history rewrite is permitted.

Evidence is under `E:\CodexArtifacts\guideXOSServer_NAVIGATOR_JAVASCRIPT\JS135`. The independently verified preflight bundle is `recovery\JS135-preflight.bundle`, SHA-256 `717851cafd00d16aab5d556189ca837df0e80c5532b8dbd5dda4d53e998d7b29`.

## Call graph and ownership

```mermaid
flowchart TD
    A[Hosted script evaluator] --> B[Native JSON.parse]
    B --> C[Recursive strict JSON parseValue]
    C --> D[Shared Value object and string stores]
    D --> E[Shared iterative revivePortableJson]
    E --> F[invokeJsonCallback]
    F --> G[User function in hosted evaluator]
    F --> H[Native callable]
    F --> I[Host callable / Navigator adapter]
    G --> J[Nested JSON.parse or JSON.stringify]
    H --> J
    I --> G
    A --> K[JSON.stringify portable serializer]
    K --> L[toJSON callback]
    L --> G
    K --> M[Hosted serializer fallback]
    M --> L
```

JSON parse, reviver, and serializer share one `RuntimeContext`, realm, object/string stores, limits, and evaluator. Each parse owns local decoded/key scratch and, when a reviver is supplied, local traversal/snapshot vectors. A callback keeps its native hosted evaluator frames and parent operation locals alive while a nested operation runs. The JS129 active-execution guard remains in place: nested JSON calls reenter through the current evaluator; JS135 does not recursively start a second top-level execution or bypass the guard.

The strict parser recursively descends `parseValue`, with JSON depth limited to 32. It completes before the iterative, shared `revivePortableJson` begins. The shared reviver uses explicit traversal frames and snapshot buffers; it performs post-order visits, snapshots property keys, then reads live values when each child is visited. This preserves mutation of later properties, deletion through `undefined`, replacement, Array holes, and root-holder behavior.

`invokeJsonCallback` dispatches User, Native, and Host function records in the hosted build. User code can invoke nested JSON builtins. Native JSON entry points remain on `invokeNative`. Host callables go through `invokeHostMethod` and the adapter’s reentry policy. The Navigator adapter permits selected synchronous reentry (including host collection callbacks and event dispatch); those service callbacks may themselves enter JavaScript and are not covered by the stack harness. A thrown runtime error unwinds the local parse/serializer vectors, while completed callback side effects remain committed.

The selected portable path shares the parser, reviver, serializer, Value and store code, and caller-backed execution. It supports the qualified User callback subset. Native/Host callbacks and callback bodies rejected by portable preflight fail explicitly; hosted fallback support must not be inferred to be portable. JS135 did not change these boundaries or add another executor/parser.

### Supported combinations exercised

| Combination | Result and bound |
|---|---|
| `JSON.parse` without reviver | Shared parser; JSON depth limit 32; decoded buffer reserves up to 64 KiB and parser key scratch up to 8 KiB under default limits, independent of short source length. |
| `JSON.parse` with reviver | Shared iterative post-order traversal; 33 maximum traversal frames at configured depth 32; hosted callback dispatch; maximum full-capacity local vectors total 390,568 B per active parse. |
| Reviver calls another parse repeatedly | Same realm and shared call-frame accounting. The tested callback chain admits 32 reviver callbacks and rejects admission of callback 33 with `CallDepthExceeded`. |
| Reviver calls supported JavaScript | Hosted User callback execution is supported within call-depth and step limits. |
| `JSON.stringify` with `toJSON` | Shared portable traversal; callback can reenter. Tested nested failure unwinds and a later stringify succeeds. |
| Serializer fallback invoking `toJSON`, then nested JSON | Hosted-only fallback supported by the existing evaluator. The 32-deep tree plus recursively nested stringify reaches 32 active `Serialize` and 32 `HostedSerialize` operations and stops at shared call-depth admission. |
| Native/Host callbacks through portable reviver/serializer | Unsupported and reported; no fabricated callback result. |

A recursive nested parse consumes both the Native JSON call frame and the User callback frame for each recursive layer. Thus the existing 64-frame limit permits 32 recursive parse/reviver pairs in the tested path, not 65 simultaneously active parses as JS134’s single-callback arithmetic assumed. Other call patterns can use the frame budget differently; this is not a universal count of all possible parse operations.

## Stack composition and guarded evidence

GCC 15.2.0, C++17, AMD64 MinGW `-O2 -fstack-usage` static frames from the hosted build include:

| Function | Static frame |
|---|---:|
| `parseValue` | 224 B |
| `parseJson` | 1,536 B |
| `invokeNative` | 560 B |
| `invokeFunction` | 592 B |
| `invokeJsonCallback` | 1,152 B |
| `revivePortableJson` | 784 B |
| `evalExpression` | 352 B |
| `evalBinary` | 240 B |
| `evalAssignment` | 368 B |
| `evalCall` | 368 B |
| `executeStatement` | 288 B |
| `executeStatementList` | 224 B |
| hosted serializer callback frame | 1,024 B |
| recursive hosted `emitValue` lambda | 400 B |

These are individual compiler reports, not a full link-time call-chain bound. In supported JSON parser recursion, each nested JSON container enters another `parseValue` and depth is rejected before entering beyond 32. Reviver traversal itself is iterative. The hosted fallback serializer’s recursive `emitValue` descends no deeper than the JSON nesting limit of 32 for one operation. A callback can start another serializer before the previous one returns: the existing 64 call-frame admission limit bounds tested callback nesting, and the deep fallback harness observed 32 active serializer pairs. The emitter frames alone therefore account for up to `32 * 32 * 400 = 409,600 B` in that composition; evaluator, dispatch, and unwind frames add to it. This source-derived subtotal is not a complete worst-case stack number.

The hosted evaluator remains unresolved. Parser additive/multiplicative productions fold operators in loops and can construct left-deep ASTs. `maxExpressionNesting` guards parser recursion but does not guard `evalExpression` recursion across that AST. The token and AST limits make each accepted program finite, but no pre-entry native-stack admission limit ties that shape to a configured hosted stack. The source frames above do not establish a safe maximum. Also unresolved is composition with Navigator HostAdapter reentry/event callbacks. No overflow was intentionally induced.

The harness creates a dedicated Windows thread stack, queries and verifies the 4 KiB `PAGE_GUARD`, runs each case in a separate child process, uses a bounded harness wait, and reports process/test exits. Instrumented high-water uses GCC `-finstrument-functions` RSP observations. Results are for project frames and the tested workloads, not Windows/CRT/third-party frames or every accepted evaluator path.

| Case | Stack reservation / verified guard | JSON depth | Callback count | Max active operations | High-water / observed margin | Tracked C++ `new` peak | Alloc/free calls | Result |
|---|---:|---:|---:|---:|---:|---:|---|
| Mixed parse/reviver/serializer semantics | 256 KiB / 4 KiB | 2 | 21 callbacks in fixture | 2 parse ops | 29,816 / 228,232 B | 4,352,287 B | 163 / 163 | 10/10 |
| Repeated nested parse/reviver | 1 MiB / 4 KiB | 0 per nested input (`"1"`) | 32 admitted; 33rd rejected | 32 parse ops | 231,688 / 812,792 B | 15,951,019 B | 326 / 326 | 3/3 |
| Repeated nested parse/reviver | 512 KiB / 4 KiB | 0 per nested input (`"1"`) | 32 admitted; 33rd rejected | 32 parse ops | 232,216 / 287,976 B | 15,951,019 B | 326 / 326 | 3/3 |
| Nested `toJSON` stringify | 1 MiB / 4 KiB | 1 | 32 admitted; 33rd rejected | 32 serialize ops | 224,312 / 820,168 B | 15,606,611 B | 265 / 265 | 3/3 |
| Nested `toJSON` stringify | 512 KiB / 4 KiB | 1 | 32 admitted; 33rd rejected | 32 serialize ops | 225,320 / 294,872 B | 15,606,611 B | 265 / 265 | 3/3 |
| Nested syntax and depth errors | 512 KiB / 4 KiB | 1 and rejected depth 33 | 1 callback before each nested failure | 2 parse ops | 26,920 / 493,272 B | 3,922,391 B | 147 / 147 | 6/6 |
| 64 sequential parses then realm reset | 256 KiB / 4 KiB | 1 | 0 | 1 parse op | 17,208 / 240,840 B | 3,506,240 B | 1,263 / 1,263 | 2/2 |
| Deep hosted fallback serializer | 1 MiB / 4 KiB | 32 | 31 leaf callbacks before admission failure | 32 `Serialize` + 32 `HostedSerialize` | 583,368 / 461,112 B | 29,428,012 B | 3,210 / 3,210 | 5/5 |
| Deep hosted fallback serializer | 8 MiB / 4 KiB | 32 | 31 leaf callbacks before admission failure | 32 + 32 | 583,320 / 7,801,192 B | 29,428,012 B | 3,210 / 3,210 | 5/5 |

Fresh JS110 guarded baseline: 1 MiB reserved, 4 KiB guard verified, 28/28 checks, 237,208 B high-water, 807,080 B observed margin. JS134 recorded 237,688 B. JS135 parse/stringify recursion high-waters are below that fresh baseline; the deeper fallback serializer is 346,160 B above it because it exercises a more deeply composed callback path. These observations do not prove an upper bound.

## Temporary JSON capacity

At default limits, a reviver parse can reserve these vectors:

| Vector | Element / rule | Capacity per active parse |
|---|---|---:|
| Decoded string scratch | `char`, `min(maxRuntimeStringLength, 64 KiB)` | Up to 65,536 B |
| Parser key scratch | `char`, `32 * maxKeyLength` under the default limits | Up to 8,192 B |
| Reviver frames | 144-byte frame, `(32 + 1)` records | 4,752 B |
| Snapshot entries | 12-byte record, 4,096 entries | 49,152 B |
| Snapshot key bytes | `char`, configured total property-key bytes | 262,144 B |
| Array-index key scratch | `3 * sizeof(size_t)` per frame on AMD64 | 792 B |
| **Maximum full capacity per reviver parse** | Includes all six vectors | **390,568 B** |

These are vector capacities reserved by `resize`, not live payload. The five local vectors are destroyed on operation return/error; no vector capacity is retained by a completed `parseJson` call. JSON object/string records belong to the realm stores and can remain after a callback has run or failed; JS135 does not pretend those are temporary scratch.

JS134 multiplied 390,568 B by 65 active parses to obtain 25,386,920 B. Its 65 count treated each accepted User frame as another parse level and omitted the Native JSON frames charged by the same active call-frame limit. The JS135 nested test reaches 32 active parses before the 33rd callback is rejected. At full vector sizes that corrected arithmetic is `32 * 390,568 = 12,498,176 B`, before input/parser/store/callback allocations.

JS135's final-source instrumentation observed exactly 2,097,152 B decoded, 262,144 B parser-key, 152,064 B reviver-frame, 1,572,864 B snapshot-entry, 8,388,608 B snapshot-key, and 25,344 B Array-index scratch capacity across the nested chain: 12,498,176 B total. The 1-byte input therefore does not imply 1-byte decoded scratch in this implementation. All nested input bytes still consume the shared default 100,000-step budget through `takeByte`, but that step budget does not reduce configured vector capacity.

An optimization experiment resized parser scratch by input length and proposed releasing additional serializer snapshot/key buffers before hosted fallback. It was reverted. The source-sized parser candidate alone and the decoded-buffer-only candidate each reproduced an abnormal Navigator process exit `0xC000041D` after the aggregate checks; the broader serializer-release experiment did too, though that comparison did not isolate each individual release. These are preserved as failed candidate evidence and are not part of the final runtime contract. The final source uses the original full configured capacities.

For a maximum-size hosted stringify operation, temporary vectors permit 65,536 B output, 49,152 B snapshot entries, 262,144 B snapshot keys, and 3,072 B traversal frames: 379,904 B per active serializer before callback/evaluator storage. Nested `toJSON` stringify reached 32 active operations and its JSON-vector capacities summed to 12,156,928 B (2,097,152 B output, 1,572,864 B entries, 8,388,608 B snapshot keys, and 98,304 B traversal frames). Before hosted fallback callbacks, the existing JS134 code releases output and traversal vectors but keeps snapshot entries and snapshot keys alive. In the deep fallback case those retained vectors reached 1,572,864 B and 8,388,608 B respectively; hosted output reached 2,031,616 B. Category high-water values are not guaranteed to coincide, so their sum is an envelope, not a claim of one measured simultaneous instant.

## Allocation measurement and memory ledger

The test replaces global C++ `new/delete` in the isolated MinGW process and records current tracked bytes, peak bytes, allocation/free counts, plus per-kind JSON vector current/peak capacities and active-operation depth. The values include the test instrumentation header/alignment padding around MinGW CRT `malloc` requests. Operation-owned fixed scratch vectors resize once and do not grow after their initial resize, so their capacity is directly known; there is no global realloc categorization.

| Residency class / owner | Record and configured capacity | Measured backing / peak | Lifetime, failure and sharing |
|---|---|---|---|
| Persistent — `RuntimeContext`, parser and realm stores | Source/AST, strings, objects/Arrays/properties, functions, environments and closures. Existing configured token/AST/string/object limits apply; record sizes and each store’s backing are not isolated by this instrumentation. | Included in global C++ `new` totals; no per-record byte attribution. | Realm-owned. Objects/strings created before a callback error and earlier mutations persist until reset/destruction; no garbage collector is claimed. Shared by active nested JSON operations. |
| Execution — hosted evaluator | C++ evaluator, call/evaluation/statement frames, argument `Value`s, completion/error state and Native/Host dispatch. JS call depth is limited by existing 64 active call frames; execution steps default to 100,000. | Included in process tracked `new` peaks where allocated; native stack measured separately. No full per-frame or arena allocation ledger. | Parent evaluator frames remain live during nested operations; errors unwind operation frames. Earlier side effects remain. |
| JSON parse — local `RuntimeContext::Evaluator::parseJson` vectors | Decoded bytes, parser key bytes; optional reviver frames/snapshot entries/key bytes/Array key scratch, as detailed above. | Nested parse capacity peak 12,498,176 B in the tested 32-level chain. All JSON scratch current counters return to zero after unwind. | One set per active parse; freed at success/error. Parsed Values are realm-store allocations and are not shared with the local scratch category. |
| JSON reviver — shared traversal | 144 B traversal frame, 12 B snapshot record, bounded snapshot/key buffers and AMD64 24 B Array key area per frame. | Capacity is included in the parse vector sum; active key/frame current counts return to zero after failure. | Hosted adapter uses the shared iterative traversal. Portable storage is caller-owned and is not this hosted heap measurement. |
| JSON stringify — local `serializeJson` vectors | Output, property snapshot entries/key bytes and traversal frames; maximum 379,904 B per active operation. | Nested stringify vector-capacity sum 12,156,928 B; global tracked peak 15,606,611 B. Deep fallback hosted output vector high-water 2,031,616 B, with 9,961,472 B peak retained snapshot entries/keys across nested fallback. | Local scratch is released on return/error. The existing fallback path swaps output and traversal vectors before hosted callbacks, but retains snapshot-entry and snapshot-key capacities until each parent serializer returns. JS135 instruments these lifetimes without changing them. |
| Callback bookkeeping and number conversion | Existing callback contexts, Native/Host adapter state and fixed numeric scratch. | Callback-related C++ allocations are included in process peaks but not separately attributable. Portable number conversion uses caller/fixed scratch in its selected closure. | Callback frames stay live until callback return; native stack and JSON heap buffers have separate owners. |

The per-case tracked C++ peaks were 4,352,287 B (mixed semantics), 15,951,019 B (nested parse), 15,606,611 B (nested stringify), 3,922,391 B (nested syntax/depth failure), 3,506,240 B (64 parses), and 29,428,012 B (deep fallback). At process exit all tracked `new` bytes were zero and allocation/free counts balanced. After nested failure, the JSON scratch counters returned to zero; tracked current deltas of 678,066 B (parse call-depth failure), 678,058 B (stringify call-depth failure), and 690,564 B (deep fallback failure) reflect still-live realm/runtime records before destruction, not retained JSON vector scratch. After recovery these deltas fell to 2,288 B, 3,372 B, and 548 B respectively. After 64 sequential parses, realm-owned current bytes were +78,685 B; `RuntimeContext::reset()` returned the measured current delta to zero and a later parse passed. At process teardown all tracked blocks were released.

The tracker does not capture direct `malloc/free` not routed through C++ `new`, CRT/Windows internals, heap rounding/fragmentation, mappings, reserved thread stacks, or third-party DLL allocation. It is not whole-process resident memory and cannot be added to JSON scratch capacities as a disjoint total: the scratch is a subset of the tracked heap peak. Per-record source/string/object/closure and execution frame byte attribution remains open.

## Semantics, errors and recovery

The 40 JS135 focused checks cover the mixed semantics fixture, 32-level nested reviver and `toJSON` admission, nested syntax and JSON depth failures, same-realm recovery, 64 sequential parses/reset, and a 32-deep hosted fallback serializer composed with nested stringify. The mixed fixture verifies post-order callback order, live reads after earlier mutation, deletion, replacement, root holder, Array holes, nested parse from reviver, nested parse from `toJSON`, and hosted fallback callback behavior. JS133’s shared suite continues to qualify broader arrow receiver/lexical `this`, identity, callback ordering, mutation and portable error behavior.

The tested resource exhaustion results are explicit `CallDepthExceeded`, `JsonNestingLimitExceeded`, and syntax errors; no success value is published for failed nested operations. Callback side effects completed before failure remain visible. The existing step, string, object, argument and execution-frame limits are retained; JS135 does not lower accepted JSON limits or add a total temporary budget. A deterministic global allocation-failure injector was not added, so `bad_alloc` recovery at every allocation point and every Navigator HostAdapter error edge remain untested. Arbitrary native stack overflow and corruption recovery are not claimed.

## Freestanding, hosted regression and matrix status

The JS135 AMD64 C++17 freestanding audit used GCC 15.2.0 (`x86_64-w64-mingw32`) on the portable parser, shared reviver/callback and serializer anchors, callable execution, and Value/object/string/environment storage. It passed with 0 undefined symbols. The relocatable component is 438,685 B, SHA-256 `9390b42c85e89f6defb1e368ca400a19a3609db04c3add3b025f9d8701d2a64f`. The JS135 global `new/delete` and per-vector tracker is hosted test instrumentation in `runtime.cpp` plus the Windows guarded-stack harness; it is compiled only under the JS135 test macro and is not part of the selected freestanding object. No equivalent JS135 allocation tracker was added to portable production operations. The portable caller-backed storage and existing capacity limits remain in the selected audit. This audit does not close `RuntimeContext`, hosted evaluator or Navigator services, and does not prove guest/kernel compatibility. Mbed TLS 4.1.0 / TF-PSA-Crypto 1.1.0 pinned profile verification passed with the existing three tracked patches; no crypto configuration or dependency version was changed.

| Qualification | Fresh JS135 result |
|---|---:|
| JS109 focused baseline | 86/86, process exit 0 |
| JS110 focused baseline | 28/28, process exit 0 |
| JS132 resource suite | 27/27 |
| JS133 shared reviver | 116/116 |
| JS133 callable integration | 24/24 |
| JS134 guarded-stack lanes | 33/33 |
| JS135 reentrant-resource focused cases | 40/40 across 9 isolated child processes |
| Complete checked-in JavaScript matrix | Final-source rerun: 123/123 lanes; every direct build/test child exit code 0; no assertion-total comparison made. |
| JS109/JS110 hosted pages | Starting-HEAD binary: both pages pass. Final production candidate: JS109 app exits `0xC000041D`; JS110 page exits 0. The selected runtime object code is byte-identical to starting HEAD under production flags; the discrepancy remains unresolved. |
| Hosted Navigator aggregate | Final exact-source run: 767/774; exactly the same seven known CSS checks fail as the starting-HEAD binary. The smoke wrapper exits 1; the final Navigator app exits `0xC000041D`, while the starting-HEAD binary exits 0 under the same fixtures. |
| Production build | PASS, isolated candidate exit 0; 9,457,941 B, SHA-256 `2ca1dd183d8fe6440dada3dcbe35e93eb8c015ec7faa608b88303775f5aa4072`; pinned STB and Mbed TLS checks pass. GCC emitted 213 warnings across the full build, recorded in external stderr. |
| AMD64 freestanding selected component | PASS; 0 undefined symbols; 438,685 B, SHA-256 `9390b42c85e89f6defb1e368ca400a19a3609db04c3add3b025f9d8701d2a64f` |
| QEMU / QAC / guest execution | Not run by scope |

The complete-matrix direct runners emit lane status and process exits but their batch JSON contains no per-lane assertion totals for the same reporting coverage used in JS134. JS135 records the 123/123 lane result and does not compare assertion totals to JS134. JS134’s raw 19,659/19,659 across 82 reporting lanes and 84 check lines remains historical evidence, not a fresh JS135 count.

The final aggregate’s seven failed checks are exactly: CSS phase 3C baselines/clipping/hit targets/focus; CSS phase 3G parser/containing-block diagnostics; CSS phase 6A nested scrolling/fixed-descendant invariance; CSS phase 6B typed sticky diagnostics; CSS phase 6B local/nested sticky scrollports; CSS phase 6B fixed-descendant viewport invariance; and CSS phase 6C sticky/fixed/clipping/flex/extent neutrality. The final and starting-HEAD logs each contain 774 check lines and the same failure names. The final candidate’s JS109 hosted page and full aggregate end with `0xC000041D`; the starting-HEAD executable passes those app-exit checks with the same hosted fixtures. The final and starting-HEAD `runtime.cpp` preprocessed output and production-flag object file are byte-identical, so JS135 has not identified a source-level cause for this executable discrepancy. It remains a hosted regression blocker, not a pass.


### Evidence locations

- Reentrant stack/memory harness, raw stdout/stderr, `-fstack-usage`, and qualification JSON: `E:\CodexArtifacts\guideXOSServer_NAVIGATOR_JAVASCRIPT\JS135\hosted-reentrant-final5`.
- Fresh JS110 1 MiB guarded baseline: `E:\CodexArtifacts\guideXOSServer_NAVIGATOR_JAVASCRIPT\JS135\hosted-js110-stack`.
- JS109/JS110 hosted page logs: final candidate `E:\CodexArtifacts\guideXOSServer_NAVIGATOR_JAVASCRIPT\JS135\hosted-pages-exact` and `hosted-js110-exact`; controlled starting-HEAD page run: `hosted-pages-baseline-compare`.
- Final production candidate and compiler logs: `E:\CodexArtifacts\guideXOSServer_NAVIGATOR_JAVASCRIPT\JS135\production-final-copy` and `production-final-rebuild`. Candidate size is 9,457,941 B, SHA-256 `2ca1dd183d8fe6440dada3dcbe35e93eb8c015ec7faa608b88303775f5aa4072`; the build passed STB v2.30 and pinned Mbed TLS 4.1.0 / TF-PSA-Crypto 1.1.0 (three patches).
- Final exact-source hosted aggregate and starting-HEAD comparison: `E:\CodexArtifacts\guideXOSServer_NAVIGATOR_JAVASCRIPT\JS135\hosted-aggregate-final-exact` and `hosted-aggregate-starthead-comparison`. Both logs contain 774 checks and the same seven CSS failures; final app exit is `0xC000041D`, starting-HEAD app exit is 0, and both smoke wrappers return 1 due to the seven checks.
- JS109/JS110 focused and JS132/JS133 regression suites on the exact final source: `E:\CodexArtifacts\guideXOSServer_NAVIGATOR_JAVASCRIPT\JS135\hosted-regressions-exact` and `focused-exact`.
- Four exact-source matrix batch summaries and exit reconciliation: `E:\CodexArtifacts\guideXOSServer_NAVIGATOR_JAVASCRIPT\JS135\matrix-final-exact\aggregate-summary.json` (123/123, build/test exits all zero).
- JS134 guarded-stack lanes on the exact final source: `E:\CodexArtifacts\guideXOSServer_NAVIGATOR_JAVASCRIPT\JS135\stack-exact` (33/33).
- Selected AMD64 object/archive audit: `E:\CodexArtifacts\guideXOSServer_NAVIGATOR_JAVASCRIPT\JS135\freestanding-final`.
- Protected fixture hash recheck: `E:\CodexArtifacts\guideXOSServer_NAVIGATOR_JAVASCRIPT\JS135\preflight\protected-fixtures-final.json` (42/42 match); primary repo root executable, `.phase`, and generated smoke directory remain absent.
- Runtime preprocessing and object comparison: `E:\CodexArtifacts\guideXOSServer_NAVIGATOR_JAVASCRIPT\JS135\runtime-preprocess-compare` and `runtime-object-compare`; final production-flag runtime object SHA matches the starting-HEAD object.
## Dedicated stack and kernel boundary

The 1 MiB stack is only the baseline test reservation. JS135’s deepest measured case used 583,368 B with 461,112 B observed margin, but the evaluator AST path and Navigator HostAdapter callback composition do not have a complete source-derived bound. No dedicated guest stack size can be justified yet. Before future guest qualification, derive a bound or move remaining evaluator recursion behind explicit stack admission, include the Navigator host callback path, reserve a task-owned interpreter stack separate from the 16 KiB kernel boot stack, and place a verified guard/fault signal at its boundary. The runtime must report stack admission/resource failure before entering another frame.

Kernel survival additionally requires recoverable task-context faults, scheduler preemption and cancellation, time/resource quotas, isolated task address spaces/privilege, safe syscall/host-call validation, bounded callback behavior, and cleanup of a failed task’s stack and runtime ownership. JavaScript step/JSON budgets do not contain native infinite loops, invalid privileged accesses, native corruption or stack faults. JS135 changed no kernel stack, fault recovery, scheduler or task-isolation behavior.

## Gate results

| Gate | Result | Evidence / remaining limit |
|---|---|---|
| S0 Repository and recovery safety | PASS | Starting status/object connectivity verified, all 42 protected fixture hashes rechecked, and protected artifacts remain absent from the primary root. Final Git synchronization is stated after commit. |
| S1 Reentrant call-graph closure | PASS for supported JSON paths | Parse/reviver/callback/serializer ownership and hosted vs portable targets mapped; unsupported portable callbacks fail explicitly. |
| S2 Hosted stack composition | PARTIAL | JSON depth and callback tests pass; recursive accepted evaluator AST and Navigator HostAdapter reentry lack a source-derived stack admission bound. |
| S3 Temporary-memory accounting | PASS for JSON vectors and tracked C++ `new` scope | Capacities, active peaks, failure unwind and reuse measured. Direct C/Windows/third-party allocations excluded. |
| S4 Simultaneous memory residency | PARTIAL | JSON scratch is a subset of global tracked peaks; persistent/execution records and all process backing are not fully source-attributed. |
| S5 Reentrant semantics | PASS for exercised combinations | 40 JS135 checks plus JS133/JS132 regressions. |
| S6 Resource exhaustion | PARTIAL | Call depth, JSON depth, syntax failure and reuse pass; allocator failure injection and every HostAdapter edge remain open. |
| S7 Guarded-stack evidence | PASS for representative hosted cases | Dedicated stack, verified 4 KiB guard, bounded child processes, high-water/margins reported; not universal evaluator bound. |
| S8 Freestanding dependency closure | PARTIAL for JS135 accounting | Selected portable parser/reviver/serializer/callable component passes with 0 undefined symbols; the JS135 hosted allocator/vector tracker has no portable implementation in this phase. No claim for hosted RuntimeContext or full guest. |
| S9 Hosted regression parity | PARTIAL | Production build and JS110 page pass. Final JS109 page and aggregate app exit `0xC000041D`; starting-HEAD binary exits 0 under the same fixtures. Both aggregates report 767/774 with exactly the same seven established CSS failures. The executable discrepancy remains unresolved despite byte-identical production `runtime.cpp` preprocessing/object code. |
| S10 Reliable evidence | PASS with explicit scope | Child exits, raw evidence and historic/fresh distinctions retained; no JS135 assertion-total comparison. |
| S11 Guest execution-stack contract | PARTIAL | No proposed guest stack size until evaluator/HostAdapter call-chain admission is closed; kernel prerequisites remain. |

## Recommended JS136 scope

1. Add explicit hosted evaluator recursion admission or convert left-deep expression evaluation and callback entry to a bounded resumable path without changing accepted semantics.
2. Qualify Navigator HostAdapter synchronous callbacks, event dispatch, and nested JSON composition on guarded stacks; inventory indirect callback targets.
3. Attribute persistent runtime records and execution frames by owner/capacity, add bounded allocator-failure injection, and reconcile those bytes with process-level committed memory.
4. Establish configurable shared JSON temporary-memory admission if future callers can raise call-depth/step limits; test exhaustion before callbacks and preserve prior side effects.
5. Only then propose a task-owned guest stack size and qualify its guard, fault signaling and lifecycle against the kernel containment prerequisites.
