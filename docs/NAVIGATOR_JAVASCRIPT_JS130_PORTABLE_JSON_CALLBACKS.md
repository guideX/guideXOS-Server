# JS130 Portable JSON Callbacks

**Outcome A — `JS130_PORTABLE_JSON_CALLBACKS_VERIFIED`**

JS130 connects supported JavaScript `toJSON` and `JSON.parse` reviver callbacks
to the reconstructed JS129 shared callable executor. Hosted Native and Host
callbacks continue through the existing hosted dispatcher. The callback-enabled
component passes its freestanding AMD64 dependency audit, the focused and full
JavaScript suites pass, and the hosted Navigator baseline remains unchanged.

## Revision and recovered baseline

The work began on branch `NAVIGATOR_JAVASCRIPT_SUPPORT` at
`f71c5182c3075c41859279473155d9f3c42a1ac5`, clean and synchronized with
`origin/NAVIGATOR_JAVASCRIPT_SUPPORT`. That starting revision is the reconstructed
JS129 baseline; it is not claimed to reproduce the missing historical JS129
source or test cases. The independently qualified implementation revision is
`4f99b15f945262348a98eeaa20afc1632598eba1`.

Before JS130 changes, the reconstructed JS129 focused suite passed **16/16**.
The JS125–JS128 focused regressions passed **121/121**, **146/146**, **17/17**,
and **19/19**, respectively. JS124 passed **1,179/1,179**. The complete
reconstructed baseline matrix passed **121/121 unique lanes**, with
**19,349/19,349 reported assertions across 77 reporting lanes** (78 assertion
lines; JS76 reports two lines). The fresh JS129 output format is not included in
that matrix parser, so its 16 focused checks are reported separately.

The historical JS129 records reported 43/43 focused checks and a 121-lane
matrix total of 19,538. The reconstructed baseline does not claim equivalent
coverage. The 189-check difference from the common 19,349 total is explained by
the historical JS129 matrix row repeating 146 JS126 checks and adding its 43
historical JS129 checks. The reconstructed JS129 focused suite instead ran
separately at 16/16. Seven independent JS129 assertions were added during this
work for Native/Host rejection, typed noncallable errors, cleanup, and recovery;
the expanded current JS129 suite passes **23/23**. This additional coverage is
not evidence that the missing historical cases were reproduced.

## Implementation

The serializer invokes a callable `toJSON` through
`PortableObjectExecutionCore::invokeCallable`, using the existing AST,
FunctionStore, environment and string stores, object store, and caller-backed
execution arenas. The runtime supplies the current realm's global environment
explicitly. The reviver keeps the JS110 iterative post-order traversal and now
uses that same callable entry for each user callback. No second interpreter,
parser, serializer, or object store was added.

The serializer performs `toJSON` lookup through the object store, including
inherited properties. It passes the property key and the original object as the
ordinary callback's receiver; arrow callbacks retain lexical `this`. A
noncallable `toJSON` value is ignored. Callback replacements are serialized in
place: object properties with an undefined/function/symbol result are omitted,
array entries become `null`, and a top-level omitted result becomes
`NoResult`. Cycle checks occur after replacement, and shared noncyclic aliases
are serialized at each occurrence.

Reviver callbacks receive the holder and key, including the root holder's empty
key. Traversal is post-order. Object keys and array lengths are snapshotted,
then values are read live when visited; mutations to a later sibling are
visible, while inserted keys are not added to the current traversal. Returning
undefined deletes an object property or creates an array hole without
shortening the array. Earlier callback side effects remain visible when a later
callback fails, and adapter metadata is synchronized so those objects remain
readable after failure.

The serializer does not restart after an observable callback. Hosted fallback
is limited to a preflight rejection before the portable callback body starts,
or a hosted-only object encountered before any callback. Callback errors after
entry remain typed runtime errors and do not trigger replay. A reentrancy guard
rejects nested JSON callback execution while a portable callback is active.

## Callback boundary

The portable executor supports the tested ordinary and arrow callback subset.
Native and Host callables remain unsupported by the portable core and are
dispatched by the established hosted evaluator, preserving existing hosted
behavior. Some user-function bodies are also deliberately preflighted to the
hosted evaluator while capability checking is conservative: member calls are
rejected at this external callback entry, and additive expressions are routed
to hosted evaluation when the callback argument span contains a string key.
These checks happen before portable body execution. Nested JSON operations that
would start another callback from inside an active portable callback return
`UnsupportedFeature` rather than reentering or corrupting the active machine.

The focused JS130 suite passes **18/18**. It covers root, nested, inherited,
and array-element `toJSON`; callback key, receiver, and arrow `this`; replacement,
omission, cycles, and shared aliases; Native callbacks on the hosted path;
reviver root and post-order behavior; snapshot/live-read mutation; object
deletion and array holes; retained mutation after typed failure; capacity
exhaustion; realm reset; and successful reuse after failure. JS130 also passes
as a lane in the full matrix.

## Qualification results

| Gate | Reconstructed baseline | JS130 implementation |
| --- | --- | --- |
| Full JavaScript matrix | 121/121 lanes; 19,349/19,349 assertions across 77 reporting lanes | 122/122 lanes; 19,367/19,367 assertions across 78 reporting lanes |
| JS129 focused | 16/16 | 23/23 after seven independent boundary/recovery checks |
| JS130 focused | — | 18/18 |
| JS109 hosted page | 86/86 | 86/86 |
| JS110 hosted page | 28/28 | 28/28 |
| Hosted Navigator aggregate | 767/774 | 767/774 |
| Strict C++17 production build | Pass | Pass |
| AMD64 freestanding callback component | Pass for JS129 core | Pass for the callback-enabled shared component |

The matrix assertion totals are summed from every matching assertion line in
each selected successful child process. JS76 has two such lines in one lane.
The current total is the reconstructed common baseline plus the 18 JS130
assertions. JS129's separately formatted focused output remains separately
reported. The hosted aggregate has the same seven established CSS failures in
phases 3C, 3G, 6A, three checks in 6B, and 6C; no JavaScript or JSON failure was
introduced.

Both production builds used the pinned Mbed TLS dependency and passed the
strict C++17 build. The baseline candidate is **9,440,079 bytes** with SHA-256
`953A003F7E7C9C23C77CEF9C3FCACAED357927E8A235C353A7EFDAED0989896A`. The
JS130 candidate is **9,525,013 bytes** with SHA-256
`C877147CDC663009616D28EF730BFD51A410F4AC4AF076D6E157F95E44EF6898`. Both
candidates and their build logs are kept under `E:\CodexArtifacts\j130`; neither
candidate was left at the repository's `guideXOSServer.exe` path.

The AMD64 audit used GCC 15.2.0 targeting `x86_64-w64-mingw32`, C++17,
`-ffreestanding -fno-exceptions -fno-rtti -nostdlib -nostdinc++`, and the
established bare-metal profile. The callback-enabled PE/COFF relocatable
component and archive have zero undefined symbols. The audit found no
prohibited symbol, hosted import, TLS dependency, or unsupported static
constructor. The audited component is **336,185 bytes**, SHA-256
`74E4DD741CB232AC8115367B125C99A4B396339D9514C506A7E5E004CB158707`.
This is a compile/link/dependency result; `guestExecution` is false. No QEMU,
QAC, kernel-format integration, or guideXOS guest execution was performed.

## Capacity, memory, and stack

The qualified limits remain 64 logical JavaScript calls, 4,096 execution
frames, 512 argument Values, 100,000 execution steps, 256 AST/preflight levels,
65,536 preflight work units, and JSON nesting depth 32. A `Value` is 16 bytes,
a call frame 80 bytes, an execution frame 112 bytes, a JSON traversal frame
96 bytes, and a property-key snapshot entry 12 bytes.

| Caller/runtime backing | Capacity estimate |
| --- | ---: |
| 64 call frames + 512 Values + 4,096 execution frames | 472,064 B |
| 64 KiB JSON output + 4,096 key entries + 256 KiB key bytes + 32 traversal frames | 379,904 B |
| Invocation and JSON buffers live together | 851,968 B |
| Maximum object/property/array pools | about 585,728 B |
| String records and bytes | about 327,680 B |
| Environment records, bindings, and name arena | about 1,753,088 B |
| Function records | about 196,608 B |
| Persistent pools plus invocation and JSON buffers | about 3,715,072 B |

The final row is a configured-pool estimate, not total process memory. It
excludes parser/AST/token storage and hosted adapter/vector overhead. The
portable execution arenas are caller-backed; hosted runtime vectors still use
heap storage.

GCC AMD64 static stack-usage figures include a 928-byte portable JSON callback
adapter, 448-byte C ABI callable entry, 464-byte execution-machine expression
frame, 256-byte AST preflight frame, 240-byte object snapshot frame, 144-byte
serializer error frame, and 112-byte quoted-UTF-8 writer frame. The hosted
JS110 report includes 1,536 bytes for `stringifyJson`, 1,072 for `parseJson`,
1,936 for `Navigator::renderDocument`, and 4,752 for the inline-flow lambda.
These are individual static frame measurements, not a whole-interpreter bound
or a total call-chain stack proof. No 16 KiB kernel boot-stack safety claim is
made, and kernel stack allocation was not changed.

## Run notes and preserved state

The detached baseline began at the exact starting commit and was tracked
separately from JS130 evidence. Early matrix collection attempts were excluded:
one stopped at an `Add-Content` harness error, and one invalid PowerShell
executable lookup produced no valid lane results. In the corrected baseline
run, children initially lacked the Windows PowerShell module path and could not
load `Get-FileHash`; JS74 and JS76 also exceeded the initial 180-second limit.
The corrected retries set the module path, used a 900-second limit, and passed
22/22 retry lanes, including isolated JS74 and JS76 runs. The final deduplicated
baseline has exit code zero for all 121 lanes.

The first current-tree matrix attempt collected 80 lane processes before it
stopped without a summary. Its three 180-second timeouts were JS74, JS75, and
JS76. Four bounded corrected batches collected the remaining/repeated lanes;
all 122 unique lanes have successful captured child exit codes. The merged
current evidence contains 154 process records because previously completed
lanes were re-run, and the summary selects one passing record per lane. An
initial JS130 fixture attempt used an unsupported conditional expression and
reported 14/18; the fixture was rewritten using the supported subset and the
final focused run passes 18/18. The initial clean baseline build also lacked
the pinned `third_party/mbedtls` checkout; the pinned dependency was staged and
the strict baseline and JS130 builds both passed. The bundled bootstrap Python
initially lacked `jsonschema`; the retry with the installed system Python
passed the pinned bootstrap checks.

The protected historical `guideXOSServer.exe` was absent at entry, so it was
not overwritten. Production candidates remain external. All 42 generated
fixture entries and hashes match the saved baseline manifest, `.phase` remains
absent, and `guideXOSServer.exe` remains absent from the repository root.

Raw logs, child exit records, matrix summaries, production candidates,
hosted-aggregate logs, manifests, and audit outputs are under
`E:\CodexArtifacts\j130` and the detached recovery run under
`E:\CodexArtifacts\guideXOSServer_NAVIGATOR_JS_SUPPORT\JS130`.

## JS131 scope

1. Refine callback capability preflight for member calls and string addition so
   more callback bodies can use the portable executor without changing
   coercion or replaying effects.
2. Specify and test nested JSON callback/reentrancy behavior, including which
   nested operations can be supported safely.
3. If the original JS129 test source is recovered, compare its missing cases
   against the reconstruction and add individually meaningful tests.
4. Revisit complete memory and call-chain stack accounting before any guest
   integration; the present freestanding audit does not establish boot-stack
   safety.
