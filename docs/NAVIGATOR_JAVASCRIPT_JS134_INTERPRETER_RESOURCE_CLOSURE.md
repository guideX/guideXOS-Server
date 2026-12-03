# Navigator JavaScript JS134 — interpreter resource closure

## Result

**Outcome B — `JS134_INTERPRETER_RESOURCE_CLOSURE_PARTIAL`.** The source audit,
fresh guarded stack runs, caller-backed memory ledger, hosted callback
regressions, freestanding dependency audit, and the full smoke matrix pass for
the tested configurations. The measured limits do not yet prove a complete
worst-case bound for every hosted reentrant callback and every allocator, or
for the production Navigator entry and ABI. No guest execution, QEMU run, QAC
run, or kernel-stack change was performed.

The JS134 source change is confined to the test harness: it adds a bounded
right-associative assignment stress case and emits a separately named boundary
error. The interpreter implementation was not changed. Qualification helpers
and this report are new. All binaries, logs, matrix outputs, and dependency
artifacts remain outside Git under
`E:\CodexArtifacts\guideXOSServer_NAVIGATOR_JAVASCRIPT\JS134`.

## Checkout, preservation, and dependency profile

The checkout is `D:\dev\guideXOSServer_NAVIGATOR_JAVASCRIPT`, branch
`NAVIGATOR_JAVASCRIPT_SUPPORT`, starting commit
`c78d8de1a56c5b0a1049823871427b0cf0b97fb0`. JS132 and JS133 are ancestors of
that commit; connectivity verification passed. The verified JS133 recovery
bundle at
`E:\CodexArtifacts\guideXOSServer_NAVIGATOR_JAVASCRIPT\JS133\V1_20261202_c78d8de1\JS133.bundle`
contains the starting branch tip. The D checkout has no generated hosted
fixture directory. The protected E-drive `navigator-smoke\generated` copy
contains 42 files and was not written by JS134.

The pinned Mbed TLS profile was absent at preflight. The repository bootstrap
restored the locked Mbed TLS 4.1.0 and TF-PSA-Crypto 1.1.0 revisions with all
three tracked patches. Its profile/hash verifier passed. The restored
dependency is ignored by Git; no tracked dependency or product source changed.

The configured SSH remote rejected the available key, anonymous HTTPS required
credentials, and GitHub CLI is unavailable. No credentials or Git configuration
were changed. The branch could be committed locally, but could not be pushed.

## Interpreter call paths and recursion boundaries

```mermaid
flowchart TD
    S[Script source] --> L[Lexer and caller token buffer]
    L --> P[Recursive descent parser and AST arena]
    P --> X[Hosted evaluator or portable execution machine]
    X --> JP[JSON.parse: strict JSON parser]
    JP --> O[Shared Value and object stores]
    O --> R[Shared iterative post-order reviver]
    R --> C{Callback adapter}
    C --> H[Hosted RuntimeContext evaluator]
    C --> F[Freestanding JS130 callable entry]
    X --> JS[JSON.stringify serializer]
    JS --> T[toJSON callback adapter]
    T --> H
    T --> F
```

The shared JSON reviver is `navigator_javascript/json_reviver.inl`; both
`RuntimeContext::Evaluator::parseJson` and the portable JS133 probe call
`revivePortableJson`. The hosted adapter uses hosted `std::vector` storage and
`invokeJsonCallback`, which may invoke User, Native, and Host functions. The
selected freestanding probe supplies caller-owned arrays and enters the JS130
User-callable implementation. It does not claim Native or Host callback
support.

| Path | Source bound | Native C++ recursion or storage |
|---|---|---|
| Script parse | `maxParserDepth=256`, `maxExpressionNesting=256`, `maxBlockNesting=128`; parser stack budget 96 KiB with 4 KiB entry reserve | Recursive descent is guarded by `DepthGuard`, `ExpressionGuard`, and `StackGuard`; unary prefix chains are consumed iteratively. The software budget returns `ParserStackBudgetExceeded` before another guarded frame is entered. |
| JSON parse | `maxJsonNestingDepth=32`, max input 64 KiB | JSON `parseValue` recurses by JSON container depth. It completes before the reviver begins. |
| Shared reviver | Default max depth 32, array length 1,024, 256 properties/object, 4,096 snapshot entries, 256 KiB snapshot key bytes, 100,000 steps | Iterative traversal with caller-provided frames and key/snapshot storage; no native recursive walk. |
| Portable callback execution | 4,096 execution frames, 64 call frames, 512 argument Values by default | Expression execution and AST preflight use explicit caller storage. The logical call-depth bound does not create one C++ frame per JS call. |
| Hosted callback execution | 64 active User function calls by default; same JSON depth limit 32 | `RuntimeContext::Evaluator::invokeFunction` executes User callbacks and can reenter `JSON.parse`/`JSON.stringify`. Nested User calls are native recursion capped by `maxCallDepth`; every nested `parseJson` keeps its temporary vectors alive until that nested traversal returns. |
| Serialization | JSON nesting is capped at 32 | The shared serializer uses traversal frames; hosted output, key snapshots, and callback adapters allocate vectors. A `toJSON` callback may call back into the hosted evaluator. |

The hosted callback limit is independent of the JSON nesting limit. A
callback-created object is still checked against the JSON/reviver depth when
visited. JS110's recursive nested-reviver case reaches the existing call-depth
failure and its nested parse/stringify/Array callback case passes. The portable
callback realm does not install JSON builtins, so that nested JSON scenario is
explicitly outside the portable callable subset.

## Stack qualification

The direct GCC `-fstack-usage` report for the selected freestanding closure
records static frames under C++17, GCC 15.2.0, AMD64 PE/COFF. Notable frames are:

| Function | Static frame |
|---|---:|
| `ParserState::parseAssignmentExpression` | 1,328 B |
| `ParserState::parseUnaryExpression` | 352 B |
| `PortableJsonParserImpl::parseValue` | 224 B |
| `parsePortableJsonBinary64` | 128 B |
| `revivePortableJson` | 688 B |
| freestanding `invokeReviverCallback` adapter | 928 B |
| `gxos_js130_invoke_callable_entry` | 448 B |
| portable `runExecutionMachine` | 448 B |
| portable `machineRunExpression` | 464 B |
| portable `preflightAst` | 256 B |

These are per-function frame sizes, not a link-time composed bound. The parser
adds 32 bytes of headroom to its measured recursive frames before charging the
96 KiB software budget. The accepted assignment test demonstrates that this
guard rejects an additional recursive call without forcing a stack overflow.

| Isolated case | Usable stack / guard | Observed high-water | Observed margin | Boundary and recovery |
|---|---:|---:|---:|---|
| Portable JSON/reviver/callback/serializer pipeline | 131,072 / 4,096 B | 14,856 B | 116,216 B | 33 reviver callbacks; callback logical depth 64; toJSON callback exercised; 23/23 checks |
| Parenthesized parser | 131,072 / 4,096 B | 12,680 B | 118,392 B | 255 levels accepted; next level returns `NestingLimitExceeded` (8); 6/6 checks |
| Right-associative assignment parser | 524,288 / 4,096 B | 185,272 B | 339,016 B | 66 operators accepted and executed; 67th returns `ParserStackBudgetExceeded` (26); recovery parse succeeds; 4/4 checks |

The first two rows use an isolated AMD64 child process with a protected 4 KiB
guard page. The third uses a larger isolated stack so it can measure the
deepest accepted assignment chain without entering the guard. No overflow was
forced. Instrumented high-water values include `-finstrument-functions` hook
frames and are observations for these inputs; they are not production
worst-case promises.

The complete JS110 hosted callback suite was also built with function-entry
instrumentation and run on a separate 1 MiB Windows thread stack with an OS
guard page. The hosted-stack evidence records a verified 4 KiB guard, 237,688 B
instrumented stack high-water, 806,792 B observed margin, and all 28 JS110
checks passing. A custom global `operator new` replacement corrupted the MinGW
regression process, so it was discarded and no hosted heap high-water is
claimed. The stack run qualifies the existing hosted regression scenarios,
including the depth-limited nested reviver case. It does not cover every
accepted expression shape, external CRT frames, or the production Navigator
caller stack.

## Simultaneous memory ledger

The portable harness uses fixed caller-owned arenas. Its 8.48 MiB configured
backing (8,484,928 B) and 8.54 MiB committed backing (8,536,064 B) include the
token/AST/parser, environment/binding, function/call, runtime string/object,
JSON, serializer, and reviver arrays listed in the harness. They are reserved
capacity, not live payload. The measured payload high-water is reconciled as:

| Component | Bytes | What is included |
|---|---:|---|
| Live script/program | 156,868 | Source bytes, tokens, AST nodes/children, parser scratch high-water, environment records, bindings and names, runtime strings, functions, objects/properties/names, call frames, arguments, and execution frames. These remain live while JSON callbacks run. |
| Separate JSON parse/serialize sample | 19,142 | JSON input, live object/property/string payload, traversal frames, key/snapshot storage in use, and serialized output for that measured JSON pass. |
| Reviver-added live payload | 155,413 | Deep JSON values plus callback environment/binding/name additions, call/argument/execution/preflight frames, reviver frames, snapshots, and key scratch. The observed callback additions are 2,112 environments, 2,112 bindings, 6,336 name bytes, and 33 reviver frames. |
| Simultaneous program + reviver peak | **312,281** | `156,868 + 155,413`; the maximum reconciled portable payload high-water in this harness. |
| Tracked C++ `operator new` in portable probe | 0 calls / 0 B | Applies only to the instrumented portable path; the fixed caller arenas are preallocated. |

The independent JSON sample's 19,142 B is not added to the 312,281 B reviver
peak: the harness tracks the highest concurrent phase, rather than summing
allocations from separate parse, serialization, and reviver phases. The
parser-only lane separately reports 31,366 B of simultaneous source, AST, and
parser scratch. The pipeline's program payload already includes the executing
script's source and AST while JSON parsing and reviver callbacks are active.

The hosted path has materially different simultaneous allocations. At the
default limits, each active hosted `JSON.parse(text, reviver)` resizes these
temporary vectors: 65,536 B decoded-string scratch; 8,192 B key scratch
(`32 * 256`); 4,752 B traversal frames (`33 * 144`); 49,152 B snapshot entries
(`4,096 * 12`); 262,144 B snapshot key bytes; and 792 B Array-index key bytes
(`33 * 24`). That is **390,568 B of explicit vector capacity per active
reviver parse**, before vector metadata, parser/store activity, callback
allocations, or allocator overhead. Up to 64 User calls are permitted; nested
revivers can keep multiple parse frames and their buffers alive concurrently.
In the existing recursive `again` case, the outer parse plus 64 accepted User
calls can leave 65 `parseJson` invocations active before the next User call is
rejected. The six temporary vector capacities above therefore scale to
25,386,920 B in that default-limit pattern, before context storage, callback
allocations, and allocator overhead. This is source-derived capacity, not a
measured process heap peak. Direct C allocation, CRT overhead, and every
`JSON.parse`/`JSON.stringify`/`toJSON` reentry combination remain unmeasured.

`RuntimeContext` also sizes long-lived vectors for environments, bindings and
names, runtime strings, objects, properties and names, Array elements,
functions, call frames, argument Values, and portable execution frames.
`JSON.stringify` allocates output, traversal, snapshot-entry, and snapshot-key
vectors; hosted adapters may create additional `std::string` and `std::vector`
temporaries. The portable 312,281 B result is not a whole-process or hosted
peak. Whole hosted allocator accounting, allocator fragmentation, `malloc`
outside C++ `operator new`, and all callback/serialization reentry combinations
remain unqualified.

## Qualification results

Fresh strict C++17 runs used GCC 15.2.0 targeting `x86_64-w64-mingw32`:

| Qualification | Result |
|---|---:|
| JS133 shared reviver semantics, mutation/deletion/Array holes, cleanup and reuse | 116/116 |
| JS133 actual portable callable adapter, callback errors and same-realm recovery | 24/24 |
| JS132 resource closure regression | 27/27 |
| Hosted JS109 regression | 86/86; strict compile and process exit 0 |
| Hosted JS110 regression | 28/28; strict compile and process exit 0 |
| JS110 hosted callback suite on guarded thread stack | 1 MiB reserved; 4 KiB guard verified; 237,688 B high-water; 806,792 B observed margin; 28/28 checks |
| JS134 guarded stack lanes | 33/33 checks across pipeline, parentheses, and assignment cases |
| Complete checked-in Navigator JavaScript smoke matrix | 123/123 lanes; every primary build/test exit code verified |
| JS134 raw matrix assertion output | 19,659/19,659 across 82 reporting lanes and 84 check lines |
| Freestanding AMD64 relocatable object and archive | Passed; 0 undefined symbols; no prohibited symbols, TLS, or constructor sections |
| Pinned Mbed TLS profile | Passed after restoring the exact locked dependency profile |
| Protected generated fixture copy | 42 files on E; D generated path absent and untouched |
| QEMU / QAC / guest execution | Not run |

The freestanding component is 438,685 B with SHA-256
`9390B42C85E89F6DEFB1E368CA400A19A3609DB04C3ADD3B025F9D8701D2A64F`; it is
the selected portable closure, not `RuntimeContext`, the complete hosted
interpreter, or a guest executable.

### JS132 and JS133 matrix attribution

The 123 fresh JS134 lanes match the saved JS132 and JS133 raw stdout totals by
script: **19,659/19,659**, 84 check lines across 82 reporting lanes. No lane's
raw check count changed between these three runs. JS132's direct matrix summary
also records 19,659/19,659.

The JS133 saved summary instead says 19,379/19,379 across 79 lanes, an
undercount of 280. Its own raw outputs sum to 19,659/19,659 across 82 lanes.
The saved JS133 summary marked three output-bearing lanes as having no
assertion count: JS62r4 (113), JS122 (67), and JS129 (23), totaling 203. The
remaining 77-count difference cannot be assigned to a lane from that saved
summary because it retains only a per-lane Boolean and no assertion totals.
The lane-by-lane raw comparison has no JS132-to-JS133 or JS133-to-JS134
differences. The conservative historical JS133 summary is preserved rather
than rewritten; the raw lane evidence is the basis for the JS134 comparison.

## Remaining qualification gates

| Gate | Status | Limit |
|---|---|---|
| Parser recursion | Partial | Software stack estimates bound guarded parser frames; ABI/caller composition across every grammar shape is not proved. |
| Portable stack | Measured | Guarded high-water passes on the selected inputs; not a kernel entry or all-path proof. |
| Hosted reentrant stack | Measured for JS110 suite | Includes instrumented hosted callbacks and the existing depth-limit case; not every expression path, CRT frame, or actual Navigator caller entry. |
| Portable simultaneous memory | Measured | Fixed caller-backed arrays and live payload reconcile for the harness. |
| Hosted simultaneous memory | Partial | Default-limit vector capacity is source-derived, including the 64-call nested-reviver pattern; process heap high-water, direct C/CRT allocations, and every nested `JSON.parse`/`JSON.stringify`/`toJSON` combination are not measured. |
| Hosted/freestanding parity | Partial | Shared reviver semantics and supported User callbacks pass; hosted Native/Host integration is not part of the freestanding closure. |
| Mbed TLS profile | Pass | Exact pinned source and patch profile restored and verified. |
| Guest/kernel integration | Not run | No QEMU, QAC, guest execution, or kernel stack changes. |

JS134 is therefore **Outcome B**. A later closure would need a composed stack
proof for hosted evaluator reentry and the production Navigator ABI, plus
whole-hosted allocation accounting for nested JSON callbacks. This report does
not claim safety on the 16 KiB boot stack or on an unmeasured production stack.
