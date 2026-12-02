+# NAVIGATOR_JAVASCRIPT JS132 — Freestanding Interpreter Closure and Resource Qualification

**Outcome B — JS132_RESOURCE_CLOSURE_PARTIAL**

JS132 closes and links a selected portable interpreter component, removes the recursive evaluator fallback from the portable run entry, and adds measurable stack, memory, exhaustion, and recovery evidence. It does not qualify the whole hosted interpreter or authorize guest execution. The hosted JSON reviver remains outside the freestanding component, and the 128 KiB host measurements are high-water observations rather than a complete production call-chain bound.

## Baseline and repository state

- Repository: E:/dev/guideXOSServer_NAVIGATOR_JAVASCRIPT
- Branch: NAVIGATOR_JAVASCRIPT_SUPPORT
- Starting HEAD: e5c0509f3e2c854079da10244fecae8e19869155
- At preflight, the local branch and cached origin branch both identified the requested JS131 commit. The source tree was based on that revision.
- The final source HEAD is the commit containing this report and the JS132 changes. Its full hash and the post-commit synchronization result are recorded in E:/CodexArtifacts/guideXOSServer_NAVIGATOR_JAVASCRIPT/JS132/git-final-state.json.
- The root guideXOSServer.exe was absent before and after qualification. The repository .phase file was absent before and after. All 42 files in navigator-smoke/generated match the preserved fixture manifest by size and SHA-256.
- No QEMU, QAC, kernel integration, kernel stack change, global Git configuration change, credential change, or SSH configuration change was made.

## Implementation

The portable run entry in navigator_javascript/execution_core.h now rejects a zero-capacity execution-frame arena before preflight or script effects. It always performs iterative preflight and uses the resumable execution machine; it no longer falls back to the legacy recursive statement evaluator when execution-frame storage is missing. Unsupported portable operations fail during preflight, before earlier statements run. This change is confined to the portable core; the hosted RuntimeContext evaluator and its existing fallback remain available.

navigator_javascript/parser.cpp now preserves the original token span when parentheses group a lexical leaf such as an identifier or number. This keeps source text lookups valid without adding a new AST node kind. portableJsonNumberFormatCodeName is inline in the header and implementation include so the combined freestanding component has no duplicate strong definition.

The JS132 resource test covers missing execution frames, deterministic unsupported-operation rejection, parenthesized leaf execution, invocation-frame exhaustion, argument-arena exhaustion, retained earlier writes, and reuse of each realm after recovery. The stack harness also exercises zero-capacity JSON callback traversal storage and confirms the serializer reports exhaustion without publishing output.

## Portable subset and exclusions

| Operation or layer | JS132 classification |
|---|---|
| Lexer, AST builder, and parser with caller-provided storage | Included in the linked component. Parser recursion remains bounded by parser limits and is measured separately. |
| Iterative capability preflight and PortableObjectExecutionCore run path | Included. The caller supplies execution frames, call frames, and argument values. Zero execution-frame capacity fails before side effects. |
| Portable environments, closures, strings, objects, properties, and Arrays | Included through generation-checked stores and caller-backed storage views. |
| Strict JSON parsing and binary64 conversion | Included in the selected linked component through the existing parser and FFC number conversion. |
| Iterative JSON stringify and tested portable toJSON callbacks | Included through caller-backed traversal, snapshot, number, output, and execution storage. The matrix and callback suites exercise replacement, deletion, ordering, errors, and reuse. |
| JSON.parse reviver in hosted RuntimeContext | Excluded from the freestanding component. The current traversal and key snapshots use hosted STL-backed sidecars; JS132 does not claim reviver portability or add a second implementation. |
| Native/Host callables, Navigator DOM/network APIs, and hosted runtime adapters | Hosted-only. These require host services or hosted containers and are not part of the closed component. |
| Syntax and operations rejected by portable preflight | Unsupported by the portable subset. They fail before portable execution begins. Existing hosted behavior is preserved. |

This is a deliberately limited JavaScript subset, not a claim of complete ECMAScript support. Portable operations still require the caller to provide backing sized for the workload.

## Controlled stack measurements

The host-only AMD64 harness switches into a separately reserved stack and runs pipeline and parser cases in separate child processes. GCC 15.2.0 targeted x86_64-w64-mingw32 with C++17, optimization, frame pointers, stack-usage reports, and function-entry/exit instrumentation. The harness verifies the AMD64 entry alignment, return marker, stack reservation, guard protection, and cleanup. The 4 KiB guard page is PAGE_NOACCESS. No overflow was forced.

| Case | Usable stack | Instrumented high-water | Observed margin |
|---|---:|---:|---:|
| Portable execution, callback, and JSON pipeline | 131,072 B | 14,152 B | 116,920 B (114 KiB) |
| Parser depth and rejection | 131,072 B | 12,664 B | 118,408 B (115 KiB) |

The pipeline reaches 64 logical function calls and JSON depth 32, invokes the portable toJSON callback, tests a zero-frame traversal failure, and exercises JSON capacity and numeric-conversion paths. The parser case accepts 255 nested grouped parentheses, rejects the boundary case with parser error code 8, and verifies parse recovery. Static GCC reports include a 1,328-byte parseAssignmentExpression frame, a 352-byte parseUnaryExpression frame, and a 912-byte freestanding run-entry frame.

These are measured host high-waters for the instrumented project C++ frames in these cases. They do not include instrumentation for CRT or Windows frames, and they do not prove the worst-case recursive parser chain, hosted reviver, all error paths, or production kernel entry. The per-function .su values are not a whole-chain bound. JS132 therefore makes no safe production stack-size claim and does not qualify the existing 16 KiB kernel boot stack.

## Memory ownership, overlap, and quotas

The harness owns its backing in fixed arrays in the isolated test process. Its reported 8,429,056 bytes is the sum of configured backing members; 8,474,624 bytes were committed for those members by the host. This is reservation/commit evidence, not live payload and not total process memory. The arrays have static lifetimes for each child case.

| Component | Harness capacity | Observed use or high-water |
|---|---:|---:|
| Source, tokens, AST nodes, child IDs, parser scratch | 1 MiB source; 8,192 tokens; 16,384 nodes; 65,536 child IDs; 512 KiB parser arena | Pipeline: 2,236 source bytes, 838 tokens, 517 nodes, 258 children, 15,510 scratch bytes high-water |
| Environments, bindings, names, strings, functions | 2,048 environments; 16,384 bindings; 1 MiB names; 4,096 string records; 256 KiB string bytes; 4,096 functions | 129 environments, 193 bindings, 572 name bytes, 2 strings / 4 bytes, 64 functions |
| Portable objects and properties | 1,024 objects; 4,096 properties; 4,096 Array slots; 256 KiB property names | 2 objects, 1 property, 6 property-name bytes |
| Invocation and execution | 64 call frames; 512 argument values; 4,096 execution frames | Call depth 64; argument high-water 1; execution frames 8; preflight frames 7 |
| Callback serializer | 32 traversal frames; 4,096 snapshot entries; 256 KiB snapshot key bytes; 384 number-scratch bytes; 64 KiB output | A zero traversal-frame capacity returns TraversalCapacityExceeded, zero callbacks, and zero published output length |
| JSON readiness parser/serializer | 32 JSON objects; 256 properties; 1,024 Array slots; 128 string records; 64 KiB string and decoded buffers; 8 KiB key scratch; 32 traversal frames; up to 256 snapshots; 8 KiB snapshot keys; 384 number bytes; 64 KiB output | Depth 32; 256 properties and snapshot entries; 658 snapshot key bytes; 2,195 input and output bytes; numeric output 23 bytes |

The pipeline's calculated live program payload is 152,512 bytes. Its simultaneously live JSON snapshot/stringify payload is 19,142 bytes, for a measured combined payload high-water of 171,654 bytes. The separate parser source/AST overlap case uses 31,366 bytes by the harness payload model. It retains an already parsed source, tokens, and AST while parsing a second, deeply grouped program into separate storage; it also checks that the retained AST counts and source remain intact. These figures count used payload and live records, not allocator headers or whole-process memory. The measured C++ operator new count and bytes were both zero during the portable pipeline window; this does not describe CRT allocations outside that window.

## Exhaustion, cleanup, and reuse

- JS132 focused resource test: 27/27 checks passed with C++17 warnings treated as errors.
- Missing execution-frame storage returns ExecutionFrameCapacityExhausted before preflight and has no global side effects.
- Unsupported AST operations are rejected before earlier statements are executed.
- A missing invocation frame returns CallDepthExhausted after an earlier write remains committed; after parsing a recovery assignment and restoring call-frame storage, the same realm succeeds.
- Insufficient argument storage returns ArgumentCapacityExhausted before the function body runs; the earlier write remains, and the same realm succeeds after restoring storage.
- The callback serializer with zero traversal frames reports TraversalCapacityExceeded, invokes no callback, and publishes no partial output.
- Existing readiness probes retain exact-capacity JSON depth/snapshot success, malformed-input and snapshot/output exhaustion errors, and numeric conversion coverage.
- The parser case proves deep valid input, boundary rejection, and recovery. Existing JS130 tests cover generation reset, stale handles, callback failure, side effects, and reuse.

The focused JS132 resource evidence is under E:/CodexArtifacts/guideXOSServer_NAVIGATOR_JAVASCRIPT/JS132/resource-closure-final-20261201. Fresh stack evidence is under E:/CodexArtifacts/guideXOSServer_NAVIGATOR_JAVASCRIPT/JS132/stack-qualification-final-20261201.

## Freestanding dependency closure

The selected AMD64 component was compiled as C++17 with GCC 15.2.0 and the repository freestanding profile: -ffreestanding, -fno-exceptions, -fno-rtti, -nostdlib, -nostdinc++, no builtins, no PIC/PIE, no red zone, no SSE/MMX, and -Werror. It compiled the eight translation units listed in the qualification record:

- navigator_javascript/lexer.cpp
- navigator_javascript/ast.cpp
- navigator_javascript/parser.cpp
- navigator_javascript/value.cpp
- navigator_javascript/environment.cpp
- navigator_javascript/object_storage.cpp
- tests/navigator_javascript_js131_resource_readiness_anchor.cpp
- tests/navigator_javascript_js132_freestanding_run_anchor.cpp

The JS132 anchor includes the JS130 callback probe anchor so the portable callback implementation is linked in the same component. The relocatable PE/COFF AMD64 object is 411,921 bytes with SHA-256 462e58a3ab591c350b1c338f512be3c85b300e8680252fc06900f8ad8e7abc95. The component and archive both have zero undefined symbols. The audit found no hosted/runtime imports, C++ runtime or heap symbols, TLS or constructor sections, or recursive evaluator symbols in the selected run entry. The ABI assertions cover Value, call-frame, and execution-frame sizes. The portable run entry, readiness probe, callback probe, JSON number parser, and object-enabled execution machine are present.

This closes the selected compile/link dependency graph only. It does not establish stack qualification, kernel compatibility, reviver closure, or safe guest execution. Full logs, symbol tables, section output, and stack-usage reports are under E:/CodexArtifacts/guideXOSServer_NAVIGATOR_JAVASCRIPT/JS132/freestanding-closure-20261201.

## Regression and production results

| Gate | Result |
|---|---|
| Full JavaScript matrix primary focused binaries | 123/123 passed; all build and test process exit codes were 0 |
| Reported checks in matrix stdout | 19,659/19,659 across 84 check lines in 82 lanes |
| JS128 focused regression | 19/19 |
| JS129 focused regression | 23/23 |
| JS130 focused regression | 18/18 |
| JS131 focused regression | 12/12 |
| JS109 hosted checks | 86/86 |
| JS110 hosted checks | 28/28 |
| JS109 and JS110 production candidate pages | Both passed: HTTP 200, app exit 0, expected current URL, and no JavaScript error |
| JS132 resource test | 27/27 |
| JS132 isolated stack harness | Pipeline 17/17; parser 6/6 |
| Production candidate build | 94/94 source objects and link succeeded; candidate kept outside repository root |
| Protected fixture verification | 42/42 size and SHA-256 matches |

The checked-in PowerShell wrappers could not be run in this host: even PowerShell.exe with a trivial no-profile command hung. The 123 primary matrix compile commands, source lists, and flags were translated from the checked-in scripts and invoked directly through Node child processes; the focused executables were run and their output and exit codes preserved. Wrapper-only supplemental checks, including their stack-usage post-processing, were not represented as executed. The JS109/JS110 hosted pages were independently run using the production candidate and checked-in fixtures.

There is a historical matrix accounting mismatch. The supplied JS131 summary says 19,379 checks across 80 lanes. The preserved JS131 raw javascript-matrix.log has 84 lines labeled checks/assertions summing to 19,659/19,659, and the JS132 direct matrix outputs produce the same raw-line total. This report records the reproducible raw count and keeps the earlier summary visible; it does not claim that the two aggregation methods agree. Per-lane direct results and the reconciliation are saved in E:/CodexArtifacts/guideXOSServer_NAVIGATOR_JAVASCRIPT/JS132/matrix-direct-summary-20261201.json.

The production candidate used the source list and flags from build.bat, split into object compiles to stay within per-process time limits. It built and linked with exit code 0 from 94 sources. The build uses -Wall and -O2 but does not define -Werror; its successful compilation logs contain 213 warning occurrences, so this was a successful production build, not a warning-free strict build. The new focused and freestanding qualification builds did use -Werror. The candidate is 9,488,826 bytes with SHA-256 85bd9c932e0ee58cddc5a194479635dd2f83486449e2a5a9713b7026dacabc54. Pinned stb_image, Mbed TLS, and TF-PSA-Crypto production inputs passed their hash/version audit.

The JS109 and JS110 hosted pages passed with the candidate. The full hosted Navigator aggregate was not rerun; the prior JS131 result remains 767/774 with seven established CSS failures. It is not classified as passing here. The production candidate and logs are under E:/CodexArtifacts/guideXOSServer_NAVIGATOR_JAVASCRIPT/JS132/production-candidate-final-20261201. The repository root executable and .phase state were left absent, and all protected fixtures remain hash-identical.

## Kernel boundary and next milestone

JS132 made no kernel changes and did not launch QEMU or reserve QAC. The next guest phase still needs task-owned execution-stack allocation, a controlled entry/exit trampoline, guard/overflow behavior, stack high-water accounting, scheduler and cancellation policy, kernel survival when execution hangs or faults, and CPL3/address-space isolation or an equivalent protection strategy. Resource quotas bound interpreter-owned storage; they do not isolate native code or contain a kernel fault.

Recommended JS133: migrate the hosted reviver traversal into one shared core using caller-backed traversal frames and bounded property snapshots, retain hosted and portable adapters over that core, and test callback order, mutation, deletion, typed failure, stale handles, cleanup, and reuse. Keep the freestanding symbol audit and full-call-chain stack work as acceptance gates; do not add guest execution until those measurements and the separate kernel prerequisites are satisfied.
