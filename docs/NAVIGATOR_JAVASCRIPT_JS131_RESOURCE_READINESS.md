# JS131 Interpreter Resource Readiness

**Outcome B — `JS131_INTERPRETER_RESOURCE_PARTIAL`**

JS131 inventories the shared portable interpreter, measures target frames,
adds a small parser stack reduction, exercises combined strict JSON
parse/stringify resource failures, and audits a linked freestanding core. The
whole hosted interpreter still has recursive fallback paths and hosted-only
reviver/adaptor code, so there is no complete stack or heap bound and no full
freestanding dependency closure. This report does not qualify guest execution
or the 16 KiB kernel boot stack.

## Baseline and repository preflight

- Repository: `E:\dev\guideXOSServer_NAVIGATOR_JAVASCRIPT`
- Branch: `NAVIGATOR_JAVASCRIPT_SUPPORT`
- Starting HEAD: `d771f678ec6405c572735cc5340b3a7d26b8a51d`
- JS129 recovery: `f71c5182c3075c41859279473155d9f3c42a1ac5`
- JS130 checkpoint: `d771f678ec6405c572735cc5340b3a7d26b8a51d`
- Origin: `git@github.com:guideX/guideXOS-Server.git`
- Starting worktree was clean; `git fsck --connectivity-only` reported no
  missing or disconnected objects.
- Cached `origin/NAVIGATOR_JAVASCRIPT_SUPPORT` pointed at the starting HEAD.
  Fetch could not authenticate (`Permission denied (publickey)`), so fresh
  remote synchronization could not be verified. The JS131 commit is local and
  the branch is ahead of the cached tracking ref by one commit; the normal
  push retry also failed with `Permission denied (publickey)`.
- `.phase` was absent. The root `guideXOSServer.exe` was absent. Existing
  temporary executables did not match the protected 8,398,274-byte identity
  (`A5E439455E4D3E735DFB848EC296A3EC4B347822B21F5B1B736D51227046A971`);
  they were left untouched.
- The saved JS130 fixture manifest contains 42 entries and was preserved. The
  generated fixtures were checked against that manifest after qualification.
- The JS131 production candidate and all raw evidence are outside Git under
  `E:\CodexArtifacts\guideXOSServer_NAVIGATOR_JAVASCRIPT\JS131`.

## Supported-source dependency graph

```mermaid
flowchart TD
    S[SourceView / owned source bytes] --> L[Lexer / TokenBuffer]
    L --> P[Parser / FrontendArena]
    P --> A[Ast nodes and child IDs]
    A --> C[Iterative capability preflight]
    A --> X[Portable resumable execution core]
    V[Value and RuntimeStringStore] --> X
    E[EnvironmentStore and FunctionStore] --> X
    O[PortableObjectStore / Arrays] --> X
    J[Strict JSON parser] --> V
    J --> O
    J --> N[FFC binary64 parser]
    Q[JSON serializer / writer / traversal arena] --> O
    Q --> V
    Q --> X
    H[Hosted RuntimeContext adapters] --> X
    H --> R[Hosted iterative reviver traversal]
    H --> F[Recursive hosted evaluator fallback]
    N -. freestanding compiled .-> C
    R -. hosted STL only .-> H
```

| Layer | Actual shared source | Classification and boundary |
|---|---|---|
| Frontend | `source.h`, `lexer.h/.cpp`, `ast.h/.cpp`, `parser.h/.cpp`, `frontend_storage.h` | Shared lexer/parser/AST. Source and token views are non-owning; caller storage or hosted vectors own their bytes and records. Parser syntax and lexical-validation scratch uses a bounded arena. |
| Values and realm stores | `value.h/.cpp`, `runtime_string_storage.h`, `environment.h/.cpp`, `function_storage.h`, `object_storage.h/.cpp` | Shared `Value`, generation-checked string/object/function/environment handles, append-only closure environments, ordinary properties and Array slots. Freestanding core receives backing through storage views. |
| Preflight and execution | `execution_core.h` | Shared iterative preflight and resumable machine when execution-frame backing is supplied. The fallback `supports()` path and legacy no-frame evaluator are recursive and are not the qualified machine path. |
| JSON parser and numbers | `json_parser.h/.inl`, `json_number.h`, `json_number_impl.inl`, `third_party/ffc/ffc.h` | Strict JSON parser writes into the same string/object/Array stores. Number conversion is the bundled FFC binary64 implementation, not hosted `charconv`. Parser recursion is bounded by JSON nesting depth. |
| JSON serializer | `json_serializer.h/.inl`, `json_writer.h/.inl`, `json_number_format.h/.inl` | Shared iterative writer and traversal. `toJSON` uses the shared callable entry for supported ordinary/arrow functions. Caller supplies output, traversal, snapshot, and number scratch. |
| Reviver and hosted runtime | `runtime.cpp/.h`, `host.cpp/.h`, `navigator_script_host.cpp/.h` | `RuntimeContext` uses STL-backed pool adapters and an iterative reviver walk with per-frame key vectors. Native/Host callbacks and unsupported user-body subsets use hosted dispatch/evaluation. These paths are not in the freestanding JS131 object. |

The parse/stringify combined probe uses the production strict JSON parser,
shared stores, FFC number conversion, serializer, and JS130 callable adapter in
one link. Its test has no callback in the input. JS130 separately tests actual
`toJSON` and reviver callback ordering, replacement/deletion, side effects,
failure, and reuse. The current reviver traversal itself remains hosted-only.

## Resource limits and storage ledger

Capacities below are current default limits from source. Sizes are AMD64
compiler measurements or target `sizeof` assertions. They describe configured
regions, not observed heap allocation. The hosted runtime uses `std::vector`
and `std::string`; allocator headers, spare capacity, exception objects, and
temporary copies are not represented by the record arithmetic.

| Region | Configured capacity and record size | Capacity bytes | Lifetime and cleanup |
|---|---|---:|---|
| Source | 1 MiB | 1,048,576 | `RuntimeContext::sourceStorage_`; retained with the active AST. Same-realm execution also retains cumulative `realmSourceStorage_` (up to 1 MiB), so those strings can overlap. |
| Lexer tokens | 8,192 × 56 B | 458,752 | Token buffer lives through parse and the containing `execute()` call; released with hosted local storage. Exhaustion is a lexer error. |
| AST nodes | 16,384 × 128 B | 2,097,152 | AST retains source spans and closure nodes until realm reset. Hosted storage is vector-backed. Same-realm append temporarily keeps the pre-append parsed AST alive as well. |
| AST child IDs | up to 16,384 × 4 B in the ledger model | 65,536 | Hosted AST vector capacity is dynamic; child capacity has no independent byte arena limit. This row is a shape estimate, not a separately enforced cap. |
| Parser scratch | 512 KiB + 64 B | 524,352 | Caller-backed in portable parse; hosted parser allocates it for `parse()`. Released after parsing. It does not overlap the later execution arena in the ordinary `RuntimeContext::execute()` path. |
| Runtime strings | 4,096 × 16 B records + 256 KiB bytes | 327,680 | Append-only until realm reset; bounded failure maps to string/capacity errors. Parse failure restores entry marks. |
| Environments and bindings | 2,048 × 24 B + 16,384 × 40 B + 1 MiB names | 1,753,088 | Environment and binding records/names are retained for closures until reset. Portable stores use generation-checked handles. |
| Function records | up to 4,224 × 48 B (4,096 user + 64 Native + 64 Host-method slots) | 202,752 | Function records and closure references persist until realm reset. Actual runtime capacity is computed from the current hosted prefix and remaining limits. |
| Objects, properties, Arrays, names | 1,024 × 28 B + 4,096 × 40 B + 4,096 × 32 B + 256 KiB key bytes | 585,728 | Shared bounded pools. Per object: at most 256 properties and 1,024 Array elements; global Array slots at most 4,096. Realm reset invalidates handles by generation. |
| Calls, arguments, execution/preflight frames | 64 × 80 B + 512 × 16 B + 4,096 × 112 B | 472,064 | Caller-backed invocation storage. Preflight clears and reuses the execution-frame arena before execution; it is counted once. Logical call depth is 64, arguments are flat/shared, steps are capped at 100,000, preflight work at 65,536 and AST depth at 256. |
| JSON parser scratch | 64 KiB decoded string + 32 × 256 B key scratch | 73,728 | Hosted vectors live for the complete `parseJson()` call, including reviver execution. Parse errors roll back object/string store marks. |
| JSON serializer/callback scratch | 64 KiB writer + 4,096 × 12 B snapshots + 256 KiB snapshot keys + 32 × 96 B frames + 384 B number scratch | 380,288 | Hosted vectors remain live during `toJSON` callbacks. Writer length is published only on serializer success. |

Other effective default limits are: 64 KiB JSON input and output; 64 KiB
individual runtime strings, 256 KiB total string bytes, and 4,096 string
values; JSON depth 32; 1,024 elements per Array and 4,096 total Array slots;
1,024 ordinary objects; 256 properties per object and 4,096 total properties;
256-byte property names; 2,048 environments, 256 bindings per environment,
16,384 total bindings, and 256-byte binding names; 4,096 user functions plus
64 Native and 64 Host-method values; 64 arguments per call; and 4,096
preflight/execution frames. Parser defaults are 4,096 statements, 128 nested
blocks, 256 expression/parser levels, 64 parameters/arguments, 256 object
literal properties, and 1,024 Array literal elements.

The sum of all listed maximum region capacities is **7,989,696 bytes
(7.62 MiB)**. It is a configuration ledger total, not a simultaneous
high-water: parser scratch is released before the regular execution arena is
provisioned, and JSON parse and stringify scratch are separate stages. A
one-shot portable stringify stage using source, tokens, AST, runtime pools,
invocation backing, and serializer scratch is approximately **7,391,616
bytes**, before hosted adapter records and allocator overhead.

The caller-backed views are independently configurable, so there is no single
minimum interpreter backing that applies to every script; JS131 did not
qualify a smaller workload-specific configuration. The maximum configured
region ledger is the sum above. The largest directly observed invocation
arena peak remains 50,736 B of execution frames (JS128); JS131 directly filled
its 64 KiB JSON string/output, 1,024 Array slots, and 256-property object
limits. A future fixed-backing guest context provisioned for every default
region plus the current 128 KiB first stack-qualification target would reserve
8,120,768 B (about 7.74 MiB) before guard memory and kernel task metadata. That
is a conservative provisioning scenario, not measured simultaneous demand or
a safe allocation recommendation. The simultaneous hosted reviver estimate
includes the 73,728 B JSON parser scratch row; its extra hosted traversal
records/keys are about 0.61 MiB beyond that row, before allocator overhead.
Same-realm source/AST overlap and process-wide allocator high-water remain
unresolved.

The hosted reviver stage has additional simultaneous dynamic storage. At the
current MinGW ABI, the source-shaped `ReviverFrame` is 136 B; 33 frames reserve
4,488 B. The traversal also copies up to 4,096 `std::string` key records
(32 B each in the current standard library), up to 256 KiB of key bytes,
per-frame child keys, one 256-entry `RuntimeProperty` snapshot (56 B each plus
key strings), and the 73,728 B parser scratch. A cap-based estimate is about
**0.68 MiB** of this extra working set before vector capacity rounding and
allocator metadata. It coexists with persistent runtime stores and invocation
backing while reviver callbacks run. Same-realm execution can also overlap a
1 MiB cumulative realm source, a new 1 MiB source buffer, and the old and
pre-append AST storage. A conservative whole-hosted-context peak therefore
cannot be certified from configured records alone; same-realm and STL
allocation overhead remain unmeasured.

Other hosted-only sidecars include environment adapter wrappers, object
iterator adapters, host-object handles, host-method records, and copied host
global names. A source-shaped 64-bit layout estimate is 153,056 B for the
bounded records: 2,047 `Environment` wrappers × 32 B, 1,024 object iterator
adapters × 24 B, 2,048 host-object records × 24 B, 64 host-method records ×
24 B, and up to 256 host-global records × 48 B. Host-global names can add up
to 65,536 B; `execute()` copies the host-global spec vector while running, so
those records/names can temporarily be duplicated. These are hosted-only
estimates, excluded from the 7.55 MiB portable region sum. Navigator host state
and external host objects are also outside that sum.

### Observed portable arena use

- JS128 portable machine qualification: peak **453 execution frames**
  (**50,736 B**) at logical call depth 64.
- JS129 callable/preflight qualification: peak **386 execution frames**
  (**43,232 B**), **83 preflight frames** (**9,296 B**), call depth **64**,
  and **2** argument Values. Preflight frames and machine frames use the same
  4,096-frame backing at different times.
- JS131 direct JSON probe: parsed `{"a":[1,"x"]}` creates 2 objects, 2
  Array elements, 1 string value / 1 string byte; successful output is 13 B.
  It also parses and serializes an exact 65,536-byte JSON string input/output,
  an Array with 1,024 elements, and an object with 256 properties. The 4 B
  writer case, 33-level input, 65,537-byte input, malformed syntax, and
  constrained object/Array/string pools fail before publishing output.
- These are representative test peaks, not observed maximums for all
  configured stores. `RuntimeDiagnostics` already records hosted object,
  property, Array-slot, and environment high-water counts; the context exposes
  retained string count and bytes. JS131 did not capture those counters as one
  combined snapshot during the callback pipeline, and no process-wide heap
  high-water was captured.

## Native stack and recursion

Compiler stack reports were produced with GCC 15.2.0 targeting
`x86_64-w64-mingw32`, using `-O2 -fstack-usage`. The combined freestanding
component uses the bare-metal profile with exceptions, RTTI, standard library,
and standard includes disabled. `RuntimeContext` was also compiled as a
separate hosted target object to measure its adapter frames.

| Path/frame | Target-measured frame or estimate | Interpretation |
|---|---:|---|
| Lexer `tokenizeInto` | 304 B | Scanner is iterative; token storage is caller/vector-backed. |
| Parser `parseInto` | 688 B | Entry frame only; parser state and caller frames are not included in this number. |
| Parser `parseAssignmentExpression` | 1,328 B | Largest measured recursive-descent parser frame in the audited parser list. |
| Parser `parseUnaryExpression` after change | 352 B | Long prefix chains no longer add one native frame per operator. |
| Parser recursive budget | 96 KiB software estimate including 4 KiB entry reserve | StackGuard counts conservative per-function estimates against this budget. It does not cover the full interpreter caller chain or another compiler/profile. |
| JSON `parseValue` | 224 B × depth 32 = 7,168 B | Recursive JSON descent at the configured nesting cap. |
| Binary64 input conversion | 128 B wrapper + FFC frames; deepest measured `ffc_digit_comp` is 3,744 B hosted / 3,696 B freestanding | The visible wrapper/FFC call chain plus 32 JSON frames and JS131 anchor is at least **12,672 B** before enclosing runtime callers and other helper frames. This is a lower bound, not a complete bound. |
| JSON `parseJson` hosted adapter | 1,072 B | Individual frame; its parser and reviver callees remain active beneath it. |
| JSON `stringifyJson` hosted adapter | 1,376 B | Individual frame; serializer/callback callees remain active beneath it. |
| `invokeJsonCallback` hosted adapter | 1,168 B | Callback dispatcher frame before the portable callable machine or hosted fallback. |
| Resumable execution core | `runExecutionMachine` 448 B; `machineRunExpression` 464 B; callback invoker 928 B; callable C entry 448 B | Fixed frames per loop/entry. Logical JS calls use the caller-owned arenas; this qualified subset does not recurse natively with logical call depth. Other helpers remain in each chain. |
| Hosted recursive JSON stringify fallback | recursive lambda 416 B × up to 32 levels, plus 848 B hosted wrapper and outer stringify frame | Native/Host callback/host-object fallback only; not a guest-qualified route. |
| Hosted evaluator fallback | `evalExpression` 352 B, `evalCall` 400 B, `invokeFunction` 672 B, `executeStatement` 368 B, `executeStatementList` 160 B | Expression/statement evaluation and ordinary function calls recurse natively. AST and logical call limits constrain inputs, but a complete combined recurrence proof is not available. |

The portable execution machine and preflight walk are iterative when their
arenas are supplied. The JS128/JS129 tests verify nested ordinary/arrow calls,
closures, errors, call depth, arguments, frames, step budget, cleanup, and
reuse. The hosted fallback remains recursively evaluative, with call depth
limited to 64 and expression/parser depth limited to 256. Several evaluator
frames remain active per nested call; adding isolated peaks would be
misleading, so this report does not publish a whole-interpreter stack maximum.

The stages do not all peak together. Lexing and parsing finish before regular
portable execution storage is configured; source, tokens, and AST remain live,
but parser scratch does not. JSON parsing and binary64 conversion finish before
reviver traversal begins, so the 32 recursive parser frames are not active
under reviver callback frames. The `parseJson()` frame, decoded/key scratch,
reviver vectors, and portable invocation arenas do remain live while a reviver
callback runs. During stringify, iterative serializer frames and output
buffers remain live while a `toJSON` callback enters the portable machine.
Unsupported hosted stringify fallback adds its own depth-bounded recursive
lambda. These separate chains still need full caller-chain/high-water
instrumentation before a complete envelope can be published.

The parser-only unary conversion is narrowly tested: 200 `!` operators parse
to the same right-nested AST shape with an 8 KiB parser stack budget. The
parser’s logical nesting count still advances for every prefix operator. The
remaining parser recursion includes assignment/right-hand syntax, nested
blocks/statements, functions, parentheses, arrays, and objects. Failure clears
the partial AST and restores parser scratch marks.

The 16 KiB kernel boot stack is not a supported execution stack. The measured
JSON number path alone reaches at least 12,672 B before its caller chain, and
the parser’s estimated budget is 96 KiB. The hosted recursive evaluator and
fallback serializer are further reasons to avoid guest execution.

## Failure, cleanup, and reuse

The JS131 focused suite passes **12/12**. It checks output-capacity failure
with zero published bytes, normal parse/stringify after exhaustion, a
64 KiB JSON input/string/output that exactly reaches configured limits, a
1,024-element Array, a 256-property object, strict JSON depth, input and syntax
errors, object/Array/string-store limits, and success after parse failures.
The parser’s transactional marks release partial JSON
object and string records on pre-callback parse failure. The JS130 18/18 suite
continues to verify callback ordering, replacements/deletions, cycles,
unsupported Native/Host behavior, typed callback errors, failure after
completed mutation, no callback replay, realm reset, stale handles, and reuse.
The JS129 23/23 callable suite verifies Native/Host rejection before portable
entry, stale/noncallable errors, preflight exhaustion, cleanup, and valid
reuse. JS128 verifies execution-frame, call-depth, argument, and execution-step
failures with frames released after return.

Callback errors do not cause whole-script rollback: effects completed before
the later error remain visible. Serializer output is not returned on an error.
Nested JSON callback reentrancy remains rejected while a portable callback is
active. The freestanding core has no Native/Host implementation; hosted Native
and Host dispatch remains the established adapter behavior.

## Dedicated execution-stack contract

The future interpreter task needs a separately owned stack per execution
context. The following is a **qualification contract**, not a JS131 safety
claim:

1. Allocate an aligned stack from the task/runtime allocator before entering
   the interpreter. Keep its owner and lifetime tied to the task; do not borrow
   the boot stack or share one stack across concurrent interpreters.
2. Use 16-byte AMD64 call-boundary alignment and a controlled assembly/C++
   trampoline that saves/restores the prior stack pointer and callee-saved
   state, establishes a known entry frame, and returns through one cleanup
   path.
3. Add a guard page where the memory model permits it, or a red-zone canary
   checked on every return. Add a high-water watermark and report the maximum
   under parser, JSON, callback, and error workloads. A larger stack is not
   overflow isolation.
4. Keep the configured parser budget and all execution limits active. Do not
   reuse callback or JSON scratch while an active callback can still reference
   it. Tear down the realm and release the stack only after execution and
   callbacks have returned.
5. Treat **128 KiB** as the first instrumented qualification target only: it is
   the source-enforced 96 KiB parser software budget plus a documented 32 KiB
   (33%) initial caller/runtime reserve. It is not a proven sufficient or safe
   production stack. The hosted recursive fallback and outstanding caller
   frames must be measured or removed before acceptance; increase the target
   if measured high-water plus the approved margin requires it.
6. Require a scheduler-owned execution context, teardown on every ordinary
   error, and an explicit policy for cancellation/preemption. Cooperative
   100,000-step accounting is not preemption.

Before integration, guideXOS needs a kernel-owned stack allocator/trampoline,
overflow detection, high-water instrumentation, scheduler integration,
and fault handling. A dedicated stack alone does not isolate privileged code
or contain arbitrary faults. Native infinite loops, stack overflow, memory
corruption, CPU exceptions, and scheduler starvation require future
preemption/isolation/fault-containment work, likely CPL3/address-space support.
None of that infrastructure was changed in JS131.

## Freestanding qualification

GCC 15.2.0 AMD64 built and relocatable-linked the actual selected shared core
with C++17, `-ffreestanding -fno-exceptions -fno-rtti -nostdlib -nostdinc++`,
the compatible target headers, no red zone, and `-fstack-usage`. The
406,451-byte PE/COFF relocatable component has SHA-256
`899258E3B19AD8E03446360EDC8F08A5213737AB28E8CB2014486A13B545B1F2`.
The component and archive have zero undefined symbols. The audit found no
prohibited hosted/C++/Windows imports, TLS section, constructor section,
exception runtime, or allocator imports. Static assertions verify `Value` 16
B, `Token` 56 B, `AstNode` 128 B, call frame 80 B, execution frame 112 B,
JSON traversal frame 96 B, and property snapshot entry 12 B.

This is a closed dependency set for the selected frontend, shared stores,
iterative preflight/execution, strict JSON parser, FFC number conversion, and
callback-enabled serializer. It is **not** the complete interpreter: hosted
`RuntimeContext` reviver traversal, STL vectors and strings, Navigator host
adapters, and recursive evaluator fallbacks are not in the linked object.
Thus M7 is partial; link success is not guest execution evidence.

## Qualification results and evidence

| Test/build | Result |
|---|---|
| JS131 focused combined resource test | 12/12, process exit 0 |
| Parser long-unary regression | 200-node chain passes under an 8 KiB parser budget |
| JS128–JS130 focused regression batch | 15/15 scripts, all child test processes exit 0 |
| Full JavaScript matrix | 123/123 lanes; 19,379/19,379 reported assertions across 80 lanes; process exit 0 |
| JS109 hosted page | PASS, HTTP 200, no JavaScript error, child PowerShell exit 0 |
| JS110 hosted page | PASS, HTTP 200, no JavaScript error, child PowerShell exit 0 |
| Hosted Navigator aggregate | 767/774. Process exit 1 for the seven established CSS failures in phases 3C, 3G, 6A, three 6B checks, and 6C. No JavaScript failure was observed. |
| Strict production build (`build.bat`) | PASS, process exit 0; candidate 9,525,013 B, SHA-256 `B7D6516C45DDB873424CC25F6D27FEF2DCADFA44A5B35248F5D760F225EE9E13` |
| Combined freestanding AMD64 core | PASS; zero undefined/prohibited dependencies; no guest execution |
| QEMU / QAC / guideXOS guest | Not run, as required |

The JS109/JS110 wrapper was first launched without the Windows PowerShell
module path; that setup attempt failed before page execution. The corrected
runner supplied the system module path and recorded exit 0 for both page
scripts. The hosted aggregate exit 1 is the existing CSS baseline, not a
passing process result. The JS131 JSON test initially expected the internal
string-capacity error instead of the public `StringLimitExceeded` parse error;
the corrected run and subsequent maximum-capacity expansion pass 12/12.
Initial JS131 harness ABI/setup compile attempts were corrected before the
recorded pass.

Evidence files are under
`E:\CodexArtifacts\guideXOSServer_NAVIGATOR_JAVASCRIPT\JS131`, including
`hosted-combined-final3`, `matrix-hosted-20261129-103034-292`,
`freestanding-combined-final`, `protected-artifact-verification.txt`,
`focused-regressions`, `javascript-matrix.log`, `hosted-pages`,
`hosted-aggregate`, `strict-production-build.log`, `memory-ledger-probe.log`,
`runtime-hosted-stack.su`, and the production candidate manifest.

## Completion gates

| Gate | Result | Basis |
|---|---|---|
| M0 complete interpreter inventory | PASS | Shared core, hosted adapters, JSON paths, and selected/excluded components inventoried above. |
| M1 stack and recursion | PARTIAL | Compiler frames, parser budget, JSON recursion and native recursive hosted fallback are measured; whole call chains are unresolved. |
| M2 consolidated memory | PARTIAL | Capacities and representative arena peaks recorded; hosted STL capacity, adapter allocation overhead, and same-realm overlapping AST/source peaks prevent a complete maximum. |
| M3 limits enforced | PASS | Source limits and bounded errors remain active; focused JSON failures and prior execution/preflight limit suites pass. |
| M4 cleanup and reuse | PASS | JSON parse rollback, callback mutation/error behavior, stale handles, machine unwinding, and valid reuse are covered by JS128–JS131. |
| M5 dedicated stack contract | PASS | Ownership, alignment, capacity target, guard/high-water, entry, teardown, and scheduler contract documented; implementation deferred. |
| M6 kernel survival limitations | PASS | Distinguishes runtime errors/steps from kernel isolation, preemption, and fault containment. |
| M7 freestanding closure | PARTIAL | Selected combined portable core closes; RuntimeContext/reviver/hosted fallback are not freestanding. |
| M8 hosted regression parity | PASS | The expanded matrix passes 123/123 lanes and 19,379/19,379 assertions; JS109/JS110 pages pass; the hosted aggregate remains at its established 767/774 CSS baseline. |
| M9 process evidence | PASS | Matrix, focused tests, production build, hosted pages, freestanding audit, and aggregate results have recorded process exits; the aggregate's exit 1 is explicitly tied to the seven baseline CSS failures. |
| M10 kernel-format qualification | NOT RUN (optional) | No guest/kernel-format build was required or attempted. |

## Recommended JS132 scope

1. Make the reviver traversal caller-backed and freestanding, including
   bounded property snapshots and callback error propagation, or keep that
   feature explicitly outside the guest subset.
2. Remove or isolate recursive hosted evaluator and serializer fallback paths;
   then measure the entire selected entry chain with a stack watermark and
   guard under a controlled dedicated execution stack.
3. Replace the hosted `RuntimeContext` vectors used by the guest subset with
   explicit arenas/quotas. Measure same-realm source/AST overlap, reviver
   snapshots, adapter sidecars, and allocator overhead as concurrent peaks.
4. Integrate only after kernel task-stack allocation/trampoline, guard/fault
   containment, cancellation/preemption policy, and a user-mode/isolation plan
   are qualified. Continue to prohibit guest execution until those gates pass.
