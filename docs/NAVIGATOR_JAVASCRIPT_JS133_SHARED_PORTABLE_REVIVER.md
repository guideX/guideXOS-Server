# Navigator JavaScript JS133 — shared portable JSON reviver

## Result

**Outcome B — `JS133_SHARED_REVIVER_PARTIAL`.** JS133 moves the accepted
post-order JSON reviver into one caller-backed traversal shared by hosted
Navigator and the selected freestanding path. The shared semantic suite passes
116/116, the portable callable suite 24/24, JS109 86/86, JS110 28/28, and the
JS132 resource-closure suite 27/27. The AMD64 relocatable component includes
the shared reviver and has no undefined or prohibited symbols. Guarded stack and
simultaneous payload measurements are recorded below. The complete matrix passes
123/123 lanes and 19,379/19,379 reported assertions across 79 lanes, with every
child exit code verified. The production candidate passes the hosted JS109/JS110
pages; the hosted aggregate is 767/774 with the same seven established CSS
failures.

V7 remains partial: exercised high-water measurements and compiler frame sizes
do not establish a bound for every accepted recursive parser shape, hosted
adapter path, external runtime frame, or production kernel entry. The final
qualification details, evidence paths, and remaining limits are recorded below.

## Git and preservation

The intended checkout is `D:\dev\guideXOSServer_NAVIGATOR_JAVASCRIPT`, branch
`NAVIGATOR_JAVASCRIPT_SUPPORT`. The starting JS132 commit was
`e2a350a964cdb9c9ea62338fae0d1dcf126b6710`. Before JS133 edits, a recovery
bundle of JS132 was saved outside the repository and hashed
`ff70bfed849fea26ed9b9e1727dac10ccd0aeef500799ab75e07b5aad6c7d629`.
The earlier V0 note records the then-missing D checkout and stale remote
observation. A later check found the D checkout and confirmed the branch was
synchronized with the current HTTPS GitHub ref at the JS132 commit. The
configured SSH read failed authentication; no credentials or global Git
configuration were changed.

The checked-out repository has no root `guideXOSServer.exe`, no `.phase`, and
no `navigator-smoke/generated` directory. Production candidates and generated
hosted fixtures are kept under external `E:\CodexArtifacts` evidence paths.
The 42 protected generated fixtures were verified against the saved manifest
in the surviving E checkout (42/42); a second generated staging copy for the
hosted aggregate also matched 42/42. Neither verification writes to the D
checkout's fixture path. An initial check aimed at the absent D generated
directory recorded 0/42; the corrected E-copy and external-stage checks are the
valid preservation results. The hosted aggregate updated tracked `desktop.json`
as part of application shutdown; it was restored to the verified pre-run Git
version, and `git diff --check` is clean. All test output and large binaries
remain outside Git.

## Architecture and source ownership

`navigator_javascript/json_reviver.h` defines the typed result, error,
statistics, callback adapter, limits, storage view, and the 144-byte traversal
frame. `navigator_javascript/json_reviver.inl` contains the single iterative
post-order traversal. It uses the shared `Value`, `RuntimeStringStore`,
`PortableObjectStore`, property-key snapshot API, live property reads, and
existing object mutation/deletion APIs.

The hosted entry is `RuntimeContext::Evaluator::parseJson` in
`navigator_javascript/runtime.cpp`. It parses through the existing shared JSON
parser, creates the root holder, sizes hosted vectors from the runtime's
configured limits, and calls `revivePortableJson`. Its callback adapter calls
the established `invokeJsonCallback`, preserving the hosted Native/Host and
special hosted behavior. This hosted adapter still uses standard-library
vectors and hosted allocations; the portable core itself does not allocate
containers.

The freestanding probe in
`tests/navigator_javascript_js133_shared_reviver_anchor.cpp` runs the same JSON
parser, creates the same root wrapper, and calls `revivePortableJson` with
explicit caller-owned arenas. Its callback adapter enters the JS130 callable
entry. It accepts User functions supported by JS130 and returns a typed
unsupported result for Native/Host functions or unsupported callback bodies;
it never fabricates a successful return.

The portable reviver storage formula is capacity-dependent:

`frameCapacity * 144 + snapshotEntryCapacity * 12 + snapshotKeyByteCapacity + frameCapacity * 24` bytes,

excluding the object store, parser scratch, callback execution arenas, and
caller-owned metadata. The last term is the per-frame Array-index key scratch
(three `size_t`s). Capacities are supplied by the caller; the algorithm checks
arithmetic, indices, and each limit before use. Hosted `std::vector` sizes
derive from `RuntimeContext` limits and catch allocation and length failures.

## JS132 boundary and source audit

JS132's hosted reviver already used an iterative post-order loop, but that loop
lived inside `RuntimeContext::Evaluator::parseJson` and owned a vector of
frames, a `std::string` key per frame, and per-frame vectors of copied
`std::string` keys. It also used RuntimeContext property access and dispatched
callbacks through the hosted evaluator. The selected JS132 freestanding
component included the shared parser, stores, resumable executor, and serializer
probes, but excluded this hosted `runtime.cpp` integration. The audit found no
need to duplicate or replace the JSON parser and no recursive traversal to
flatten; the remaining portability boundary was container ownership, hosted
property/callback adapters, and their dependency closure.

JS133 moves only the traversal state machine into `json_reviver.inl`. Property
enumeration, live lookup, mutation/deletion, and callable execution continue to
use their existing shared store and callback implementations. The narrow hosted
adapter preserves `invokeJsonCallback` (including Native/Host dispatch); the
freestanding adapter uses `PortableObjectStore` and the JS130 User-callable
entry. There is no second reviver traversal.

## Semantics and failure behavior

- The root holder is a distinct ordinary wrapper object with an own empty-string
  property containing the parsed root. Root callback receiver identity is that
  wrapper. A non-`undefined` root return replaces the result; `undefined`
  deletes the wrapper property and returns `undefined`.
- Traversal is iterative and post-order. Object own enumerable string keys are
  snapshotted in store order, while each property value is read live when its
  turn arrives. Keys added after the snapshot are skipped; deleted snapshotted
  keys are visited with the current `undefined` value. Array length is captured
  once and each index is read live. Deleting an Array element creates a hole
  without shrinking length.
- Callback arguments are `(key, value)` in that order. Ordinary callbacks
  receive the current holder; arrows retain lexical `this` through JS130.
  Callback return Values preserve primitive and object/Array/function identity.
  `undefined` deletes the current property, including the root wrapper's empty
  key.
- A callback error stops later callbacks and does not publish a successful
  partial root. Earlier callback side effects remain: the hosted adapter only
  rolls back parser-created state if no callback started. The portable arena
  clears used frames, copied entries, and key bytes on success and failure.
- Snapshot copying now zeroes partially copied entry/key outputs when the
  object-store copy fails. The reviver updates its cleanup high-water
  immediately after a successful snapshot, including when the per-object
  property limit then fails. A focused regression covers this failure path.
- Errors are typed (`TraversalCapacityExceeded`, snapshot and Array-key
  capacity errors, depth/length/budget errors, callback unsupported/failed,
  mutation and object-store errors, invalid references, and arithmetic
  overflow). Hosted code maps these into the existing RuntimeError codes.

Portable callbacks can make the JS130-supported nested JavaScript calls.
Portable JSON builtins are not installed in the freestanding callback realm, so
nested `JSON.parse`/`JSON.stringify` from that callback is unsupported. Hosted
reentrancy is covered by JS110: a reviver callback performs nested
`JSON.parse`, `JSON.stringify`, and Array callbacks, and a Navigator Event
callback starts a nested reviver traversal. The hosted evaluator retains its
JSON builtins. Reentry from a serialization `toJSON` callback into additional
JSON operations is not separately covered. Serialization `toJSON` continues
to use the existing JS130 callback adapter. The portable path does not claim
Native/Host callback support.

## Qualification evidence

Evidence is stored outside Git under
`E:\CodexArtifacts\guideXOSServer_NAVIGATOR_JAVASCRIPT\JS133`.

| Check | Result |
|---|---:|
| Shared reviver semantic and cleanup suite | 116/116 |
| JS133 portable callable reviver suite | 24/24 |
| JS132 resource closure regression after storage change | 27/27 |
| JS109 strict C++17 regression after storage change | 86/86 |
| JS110 strict C++17 regression after storage change | 28/28 |
| Complete JavaScript matrix | 123/123 lanes; 19,379/19,379 reported assertions across 79 lanes; all child exit codes verified |
| Freestanding AMD64 dependency closure | Passed; 0 undefined symbols in object and archive |
| stb_image reproducibility check | Passed, v2.30 |
| Mbed TLS profile verifier | Preflight blocked: `third_party/mbedtls` is absent; dependency left untouched |
| Hosted JS109/JS110 pages | Both passed against the post-cleanup candidate; isolated process exits 0 |
| Hosted Navigator aggregate | 767/774; the same seven CSS phase checks remain failing |
| QEMU, QAC, guest execution | Not run; outside authorization |

The aggregate's seven failures are CSS phase 3C, 3G, 6A, three checks in 6B,
and 6C, matching the saved JS132 aggregate baseline. No aggregate JavaScript
check failed.

The new focused test paths independently check callback order and receiver,
root behavior, nested object/Array traversal, snapshot and live-read mutation,
replacement identity, deletion and holes, typed callback failures, storage
exhaustion, cleanup, and reuse. The hosted JS109/JS110 suites were recompiled
with the strict C++17 wrappers; both returned process exit code zero.

The complete JS127 matrix runner is bounded and records each child process's
stdout, stderr, and exit status. All 123 lanes passed, with 19,379/19,379
reported assertions across 79 assertion-reporting lanes, zero failed or
indeterminate lanes, and every child exit code verified. Its run began before
the final snapshot-cleanup edge fix; focused JS133, JS132, JS109, JS110,
freestanding, and stack checks were rerun after that fix. The first concurrently
launched hosted JS109/JS110 pair had
JS109 exit 0; JS110 printed its page PASS and HTTP 200 but then exited with
`-1073740771`. A serial JS110 retry passed and exited 0. The concurrent attempt
is preserved as an incomplete run, not counted as a pass.

The post-cleanup production candidate was built from the saved 94-source recipe
with GCC 15.2.0 for `x86_64-w64-mingw32`. It is 9,457,941 bytes (SHA-256
`83796D6EFA75A38F9FAF3B589D7B0C9A0C17ED4461B7E69F8878174955A67722`) and
emitted 213 warnings; `-Werror` was not part of that production recipe. The
hosted pages and aggregate verified that exact executable hash. The repository
root executable and `.phase` remained absent.

The aggregate wrapper and HTTP helper were copied to the external evidence
directory. The copy points at the D checkout for normal pages, the external
candidate for execution, and an external generated-fixture root for the 42
protected pages. Its only server change maps that URL prefix to the external
fixture directory; the checked-in wrapper and server were not modified.

## Freestanding and resource results

The GCC 15.2.0 `x86_64-w64-mingw32` C++17 `-ffreestanding -fno-exceptions
-fno-rtti -nostdlib` closure contains the actual shared reviver, JSON parser,
JS130 callable entry, and portable stores. The post-cleanup relocatable object
is 438,685 bytes (SHA-256
`9390B42C85E89F6DEFB1E368CA400A19A3609DB04C3ADD3B025F9D8701D2A64F`); its
static archive also has zero undefined symbols. The audit found no prohibited
symbols and no TLS or constructor sections. This is the selected portable
component, not the whole hosted RuntimeContext.

The post-cleanup isolated-stack harness used a 131,072-byte stack with a
protected 4,096-byte guard page:

| Measurement | Result |
|---|---:|
| Pipeline observed stack high-water | 14,840 B |
| Parser-only observed stack high-water | 12,664 B |
| Pipeline observed margin | 116,232 B |
| Parser-only observed margin | 118,408 B |
| Parser grouped-parentheses case | 255 accepted; boundary error code 8 |
| Forced stack overflow | No |

The largest measured target frame in the compiler report is the parser's
assignment-expression routine at 2,672 bytes; other large parser frames include
logical-or at 2,160 and logical-and at 1,280 bytes. These are per-frame static
sizes, not a composed proof for every recursive call chain. The harness's
14,840-byte high-water covers exercised parse/reviver/callback/serialization
paths only. External CRT frames, hosted adapters, unexercised recursive
grammar, and production kernel entry are outside it. It does not prove safety
on the 16 KiB boot stack or every operation on 128 KiB.

## Simultaneous memory ledger

| Item | JS133 observation |
|---|---:|
| Configured caller backing | 8,484,928 B |
| Committed caller backing | 8,536,064 B |
| Program live payload | 156,868 B |
| JSON live payload | 19,142 B |
| Simultaneous peak payload | 312,281 B |
| Reviver-attributed additional live payload | 155,413 B |
| Reviver frame high-water | 33 frames |
| Snapshot high-water | 32 entries, 32 key bytes |
| Callback logical depth | 64 |
| Callback execution/preflight frame high-water | 5 / 5 |
| Callback argument high-water | 2 Values |
| Callback environment records / bindings / binding-name bytes | 2,112 / 2,112 / 6,336 B |
| Tracked C++ `operator new` | 0 calls / 0 bytes |

The 312,281-byte value is a simultaneous payload reconciliation for the
exercised portable harness, not total process memory. It does not include
hosted `std::vector` allocations, all platform allocators, executable/runtime
overhead, or the external CRT. Zero tracked `operator new` calls only applies
to the instrumented portable path.

| Comparable measurement | JS132 accepted baseline | JS133 post-cleanup |
|---|---:|---:|
| Guarded stack size / guard | 131,072 / 4,096 B | 131,072 / 4,096 B |
| Pipeline high-water | 14,152 B | 14,840 B |
| Parser high-water | 12,664 B | 12,664 B |
| Configured caller backing | 8,429,056 B | 8,484,928 B |
| Committed caller backing | 8,474,624 B | 8,536,064 B |
| Simultaneous live payload | 171,654 B | 312,281 B |
| Freestanding component | 411,921 B | 438,685 B |
| Undefined symbols | 0 | 0 |

The increased JS133 payload includes the additional live reviver callback
environments, bindings, and names; it is measured in the same isolated
portable harness. No whole-process peak is claimed.

## Remaining gates and JS134

| Gate | Status | Evidence / remaining condition |
|---|---|---|
| V0 Git safety | Pass | JS132 bundle preserved; local and HTTPS remote matched before edits. Final push state is recorded after commit. |
| V1 shared architecture | Pass | Hosted adapter and freestanding probe invoke `revivePortableJson` in `json_reviver.inl`. |
| V2 caller-backed traversal | Pass | The portable core uses caller capacities and stable handles, with typed exhaustion results and cleanup. |
| V3 reviver semantics | Pass | Independent expected order, root wrapper, snapshots/live reads, replacements, deletions, and Array holes pass focused tests. |
| V4 callbacks/errors | Pass for qualified subset | JS130 User callbacks, ordinary/arrow behavior, side effects, nested supported calls, and typed failures pass; Native/Host remain explicit portable unsupported. |
| V5 resource safety | Partial | Frame, snapshot-entry/key, Array-index, per-object, Array-length, and step limits plus cleanup/reuse are tested. Exhaustion is not forced across every interpreter arena/allocator dimension. |
| V6 freestanding closure | Pass | Shared reviver component and archive have zero undefined symbols and no prohibited/TLS/constructor sections. |
| V7 stack qualification | Partial | Guarded high-water and static per-frame sizes are measured; the complete bound for every accepted recursion shape and production entry is not established. |
| V8 memory accounting | Partial | Configured/committed backing and simultaneous portable payload reconcile; hosted and all platform allocator activity remains outside the ledger. |
| V9 hosted parity | Pass for JS/JSON scope | JS109/JS110 native tests and hosted pages pass; the aggregate is 767/774 with seven known CSS failures unrelated to JavaScript reviver behavior. |
| V10 qualification | Pass | All 123 matrix lanes and all 19,379 reported assertions pass; child exit codes are verified. |
| V11 kernel-format integration | Not run (optional) | No kernel-format integration, QEMU, QAC, or guest execution was authorized. |

V7 is **partial**, because complete stack composition for every accepted path
and the production kernel entry is not proved. V8 remains limited to
instrumented portable activity. V9 passes for the JS/JSON scope; the seven
aggregate failures are established CSS checks. V10 passes the complete recorded
matrix. No guest execution or kernel-stack change was made.

JS134 should first close the supported-call-chain stack proof for portable
parse → reviver → callback and hosted entry, with compiler stack reports tied
to bounded recursion/depth limits and the production ABI. It should then
qualify callback-triggered nested JSON operations and account for hosted
allocations if those interactions are in scope. Guest execution remains a
separate phase and requires a dedicated stack contract; the kernel boot stack
is not an interpreter stack.
