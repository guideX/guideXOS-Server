# Navigator JavaScript JS139 portable guest contract

**Outcome: `JS139_PORTABLE_GUEST_CONTRACT_PARTIAL`.** The existing portable core now has a bounded lifecycle harness and an in-tree integration contract. Freestanding linkage passes. A stable kernel-facing C ABI, a byte-exact guest backing profile, and guideXOS process isolation/scheduling are absent, so this does not authorize guest execution.

## 1. Repository state and evidence

- Checkout: `D:\dev\guideXOSServer_NAVIGATOR_JAVASCRIPT`; branch `NAVIGATOR_JAVASCRIPT_SUPPORT`.
- Starting HEAD: `21be405ec0fe3cb8662e957f55eaa380cc1a0111` (JS138).
- Last verified remote ref: `63ece53a500202c950b4a8b2d02001453273f4bb`; the local branch was one commit ahead at start. Live HTTPS lookup still returned that ref. SSH access returned `Permission denied (publickey)` and `gh` was unavailable; no unauthenticated push was attempted.
- `git fsck --full --no-reflogs` passed. Initial worktree was clean; one ignored `third_party/mbedtls/` tree was left untouched.
- Existing JS138 E: bundles verified. `JS138-final-independent.bundle` was copied to D: on a separate physical disk and `git bundle verify` passed.
- Evidence root: `E:\CodexArtifacts\guideXOSServer_NAVIGATOR_JAVASCRIPT\JS139`.

## 2. Selected portable source closure

The engine is the existing `gxos::javascript` shared C++17 interpreter, not the hosted evaluator. The six production translation units are:

| Translation unit | Role |
| --- | --- |
| `navigator_javascript/lexer.cpp` | Bounded lexer and caller token storage |
| `navigator_javascript/ast.cpp` | AST storage, source spans, node/child arrays |
| `navigator_javascript/parser.cpp` | Parser, parser scratch, typed syntax errors |
| `navigator_javascript/value.cpp` | Value representation and RuntimeStringStore implementation |
| `navigator_javascript/environment.cpp` | Caller-backed lexical environment/binding stores |
| `navigator_javascript/object_storage.cpp` | Portable object/property/array storage |

The header/inline closure includes `execution_core.h`, `frontend_storage.h`, `function_storage.h`, `object_storage.h`, `runtime_string_storage.h`, `json_parser.h/.inl`, `json_reviver.h/.inl`, `json_serializer.h/.inl`, `json_writer.h`, `json_number.h`, and `json_number_impl.inl`. The JS133 freestanding profile also compiles three qualification anchors: JS131 resource readiness, JS132 portable run/callable entry, and JS133 shared reviver entry. These are probes, not production modules. JS130's callback anchor is included in the JS134 guarded-stack profile. The JS139 harness includes the binary64 conversion implementation in its test translation unit.

`runtime.cpp`, `RuntimeContext`'s hosted implementation, `host.cpp`, `navigator_script_host.cpp`, `navigator.cpp`, HostAdapter, Windows stack admission, and STL-backed hosted storage are outside the freestanding closure. `RuntimeContext` is a hosted facade, not the guest API. Portable execution uses the same Value, AST, environment, function, string, and object stores without allocating internally; callers supply storage views. JSON also uses caller scratch and an injected number converter.

The C++ API is source-level only. Existing `extern "C"` symbols in JS130–JS133 are qualification probes, not a stable application ABI. No parser, evaluator, object store, or JSON implementation was copied or forked.

## 3. Capability contract

| Area | Status | Contract |
| --- | --- | --- |
| Lex/parse | Supported | `Lexer::tokenizeInto`, `Parser::parseInto`, `Ast` over caller storage; bounded source/token/node/depth errors. |
| Script run | Supported, bounded subset | `PortableExecutionCoreImpl<true>::run` preflights the full AST before execution, then executes qualified statements/expressions. |
| Callable entry | Supported with limits | `invokeCallable` accepts portable user functions/closures and allowed object member callables. Invalid, stale, or realm-mismatched handles return typed errors. Same-core external reentry is rejected while a run/call is active. |
| Values, strings, environments, functions | Supported | Caller-configured stores, realm-generation tags, finite capacities. `Value` is a 16-byte in-process C++ type, not a wire format. |
| Objects and arrays | Supported with object-enabled core | Bounded portable stores; no DOM or host-object bridge. |
| JSON parse/stringify | Supported, bounded | Strict portable parser and serializer use shared Value/stores, caller scratch, depth/step limits, typed errors. |
| Shared reviver | Supported, bounded | Iterative caller-backed traversal; JS130 ordinary/arrow callback adapter and JS133 traversal are qualified. |
| `toJSON` callbacks | Qualified subset | JS130 ordinary/arrow cases pass; this does not promise general ECMAScript callback semantics. |
| Nested JSON initiated during an active portable callback | Explicitly unsupported | Returns typed unsupported/callback failure rather than recursively entering the active core. |
| Unsupported AST/syntax | Explicitly unsupported | Capability preflight returns `UnsupportedOperation` before script effects. Syntax failures remain distinct parser errors. |
| Remainder operator | Explicitly unsupported in selected executor | Remainder binary/assignment forms are rejected; lexer/parser token support does not imply execution support. |
| Native/Host functions, DOM/document/window APIs | Hosted-only | RuntimeContext/HostAdapter path; not included in the freestanding component. |
| Cross-thread calls and concurrent realms | Unqualified | JS138 ownership is hosted Navigator-specific. No portable synchronization/thread ownership is qualified; serialize calls per instance. |
| Reset/reuse/destroy | Supported at store/core adapter level | Store generations invalidate stale references; reset clears realm state. JS139 tests reset, stale handle, destroy and repeated lifecycle. A production opaque-instance wrapper remains needed for binary apps. |
| Memory/stack exhaustion | Typed capacity errors within configured bounds | Store capacities and execution limits report failures. Hardware stack overflow/native faults are outside interpreter containment. |

The selected syntax subset includes primitive values; supported unary/binary/logical and assignment forms; identifiers; declarations other than `var`; blocks, empty/expression/return statements; functions and arrows with simple parameters; calls; and object/array/member operations with the object-enabled core. Capability checks in `execution_core.h` and JSON headers plus tests define support; syntax spelling alone does not.

## 4. Existing API and caller boundary

The callable C++ entry points are `Lexer::tokenizeInto`, `Parser::parseInto`, `PortableExecutionCoreImpl<true>::run` / `invokeCallable`, `parsePortableJson`, `revivePortableJson`, and `serializePortableJson`. They take caller-backed stores/views and return typed result/error structures. There is no versioned public binary contract.

For an in-tree caller, one realm owns aligned backing and store objects configured over it. The caller retains every buffer and source byte until destroy; views borrow memory and transfer no ownership. `SourceView` is pointer plus byte length. Token/node/object/function values are handles or offsets into configured stores. Runtime strings are length-delimited UTF-8 bytes, not NUL-terminated strings. IDs are valid only for the configured generation. Check every configure/parse/run/serialize result.

Concrete lifecycle:

1. Create fresh aligned caller backing and a valid realm generation.
2. Configure environment, string, function, and object stores with views/limits.
3. Keep source bytes alive while token and AST source spans may be used.
4. Tokenize into bounded token storage; parse into caller AST and parser scratch.
5. Run capability preflight. On rejection, return its typed error without observable script effects.
6. Run the portable core; return `PortableExecutionResult`/`PortableExecutionErrorCode`, source location, final `Value`, and counters.
7. For JSON, supply decode/key/output/traversal/snapshot buffers. JSON results include typed errors and store errors.
8. Reset only while idle: increment generation, clear stores/handles, discard prior results. Never reset during active execution/callback.
9. Destroy only while idle, invalidate the generation, then release buffers and source together. Old-generation handles fail validation.

The JS139 adapter uses STL containers to allocate test backing but executes actual production runtime code. It is not an OS allocator or syscall shim and does not use `RuntimeContext`.

### Stable ABI still required

JS140 should put a thin wrapper over these same classes: versioned `extern "C"` table, opaque realm or create/destroy pair, fixed-width status values, explicit size/alignment queries or opaque placement storage, caller arena descriptors, source pointer/length, fixed-width result/error fields, and generation-scoped handles. It must validate alignment/capacity before configuration, preserve exhaustion results, and state buffer lifetime through destroy. It must not export C++ `Value` layout or STL types. This is proposed future work, not an existing syscall or symbol.

## 5. Resource and memory ledger

Defaults are ceilings, not a promise all features consume all bytes. Hosted `RuntimeContext` has vectors and hosted state excluded from the portable closure.

| Resource | Configured/default limit or evidence | Ownership/result |
| --- | --- | --- |
| Source | 1 MiB JavaScript source; 64 KiB token; JSON input 64 KiB | Caller owns bytes through parse and use of AST spans; oversized input has typed error. |
| Tokens | Default 8,192; JS139 uses 8,192 | Caller-owned token buffer; lexemes borrow source. |
| AST | Parser ceiling 16,384 nodes; JS139 uses 8,192 nodes and 16,384 child IDs | Caller-owned `AstStorageView`; parser scratch supplied separately. No universal minimum byte size asserted. |
| Parser scratch | Derived from token count; JS139 reserves 128 KiB | Caller-owned; release only after parsing is complete. |
| Environments/bindings | Defaults: 2,048 records, 16,384 bindings, 1 MiB name bytes; JS139: 512 records, 4,096 bindings, 256 KiB names | Persistent for realm lifetime so closure parents remain valid; capacity failures are typed. |
| Strings | 4,096 values, 256 KiB bytes, 64 KiB/string | Caller-owned records/byte arena; generation-scoped IDs. |
| Functions | Default 4,096; JS139 backing 512 | Caller-owned store; typed exhaustion. |
| Objects/properties/arrays | Defaults: 1,024 objects, 4,096 props, 256/object, 4,096 total array elements; JS139: 512 objects, 4,096 props, 2,048 array slots, 128 KiB property names | Caller-owned; JSON parse rolls back unpublished object/string tails on failure. |
| Portable execution | 100,000 steps, call depth 64, 64 call args, 4,096 execution frames, AST depth 256, preflight work 65,536; RuntimeContext uses 512 argument values | Caller supplies call frames, argument values, execution frames. Typed exhaustion; step limit is not OS preemption. |
| JSON | Depth 32; input/output 64 KiB in JS139; 4,096 strings/256 KiB; 32 serializer frames; traversal/snapshot/key arrays supplied | Operation scratch is caller-provided. Reviver frames use handles and offsets. |
| JS139 test backing | 8,192 tokens/nodes; 16,384 child IDs; 128 KiB parser scratch; 4,096 execution frames; 64 KiB JSON decode/output; 8 KiB key scratch; 4,096 snapshots and 256 KiB snapshot keys | Reproducible logical configuration. STL allocator overhead is outside these capacities; no total guest committed-byte count is claimed. |
| JS132/133 historical backing | JS132: 8,429,056 configured / 8,474,624 host committed / 171,654 live bytes. JS133: 8,484,928 / 8,536,064 / 312,281 live (includes 155,413 B reviver backing). | Hosted qualification evidence, not a guest minimum or per-instance requirement. |
| Native stack | JS134 guarded host: pipeline 14,856 B peak on 128 KiB usable + 4 KiB guard; parser 12,680 B same; assignment stress 185,272 B on 512 KiB + 4 KiB guard. | Observations only, not full path/worst case/guest stack bound. |
| Platform overhead | Not measured for future process | Page tables, guard mapping, kernel stack, scheduler/context and allocator overhead are uncounted. |

No minimum total memory can be stated. JS139 proves one logical backing configuration, but does not size a guest or account for STL allocator overhead. A target profile needs byte-exact `sizeof`/alignment/capacity sums, page/allocator rounding, simultaneous operation buffers and failure injection at each boundary. Do not transfer hosted allocation peaks into guest requirements.

## 6. Stack and admission contract

The interpreter cannot run on the current approximately 16 KiB kernel exception/boot stack as a supported guest configuration. Its future task/process owner must supply a dedicated writable stack, ABI-aligned on entry, with a real unmapped guard where virtual memory permits. The platform owns stack allocation and teardown.

JS134 observed 14,856 B for a callback-heavy portable pipeline and 12,680 B for parser work on 128 KiB usable guarded stacks. On a 512 KiB guarded stack, a 66-assignment accepted stress case observed 185,272 B; 67 operators were rejected and recovery succeeded. These optimized GCC hosted observations do not cover every recursive parser edge, callback/JSON transition, ABI/compiler change, error path, or guard fault. JS132/133 earlier observations (14,152/14,840 B) are not guest bounds.

64–256 KiB is a **candidate test range only**; 128 KiB is a useful first measurement. It is not an accepted guest size. JS140 needs target `.su` reports and guarded execution for maximum accepted source/AST depth, parser/executor paths, callable/JSON callbacks, errors, capacity exhaustion, overflow and recovery. Do not copy JS138's Windows 8 KiB stack-admission rule into freestanding code. A JS step budget does not stop native loops or yield to the kernel.

## 7. Reentry, typed errors, and fault boundary

One instance is single-owner and single-entry. Nested JS calls made by the evaluator and explicitly supported JSON callbacks are bounded internal operations. New external entry to an active `PortableExecutionCoreImpl` is rejected with a typed active/unsupported result before mutable state is reused. JS130 callback adapter has its own reentry restriction. Reset/destroy are idle-only. Concurrent calls, cross-thread ownership, asynchronous callbacks, and callbacks after destruction are forbidden and unqualified; a wrapper must validate state/generation before reading stores.

Typed results cover lexer/parser errors; `UnsupportedOperation`; invalid, stale and realm-mismatched references; `StepBudgetExhausted`; `CallDepthExhausted`; `ExecutionFrameCapacityExhausted`; argument/function/environment/string/object/property/array capacity exhaustion; JSON input/depth/step/callback errors; configure/allocation failure; and internal invariant failure. Diagnostics can be formatted by the caller without allocating in the engine. Never convert a failure to a fabricated value.

| Condition | Interpreter behavior | Required OS protection |
| --- | --- | --- |
| Syntax/unsupported script, invalid/stale handle | Typed rejection; unsupported program preflighted before effects | Valid caller buffer boundary. |
| Step/depth/store exhaustion | Typed bounded failure | Caller handles it; step budget is not scheduler preemption. |
| Native stack overflow/CPU exception | Not proven recoverable by portable engine | Guarded stack, privilege transition, safe kernel stack and fault-to-process termination. |
| Infinite native loop / never yields | JS step budget does not stop it | Timer preemption, cancellation and scheduler. |
| Arbitrary memory corruption | Arenas/separate stack do not contain it | Isolated address space, page permissions, user-pointer validation/copy. |
| Runtime bug | Invariants catch some invalid states, not memory safety | Process boundary and kernel fault recovery. |

## 8. Authentic guideXOS source review

Conclusions below use the repository at starting commit `21be405ec0fe3cb8662e957f55eaa380cc1a0111`:

- `kernel/core/process.cpp` and `kernel/core/include/kernel/process.h`: 16-record process stub; `create_init_process` records entry/stack top, while `schedule()` only halts. No real run queue/context restore/preemption there.
- `kernel/arch/amd64/context_switch.cpp`: initial stack alignment/context exists, but entry/return lifecycle is stubbed; entry/argument use shared globals; thread return halts; TSS.RSP0, timer preemption and FPU state are TODO. CR3 switch code exists but does not establish a full CPL3 process path.
- `kernel/core/interrupts.cpp`: three GDT descriptors (null, kernel code/data); exception diagnostics switch to a kernel-owned 16 KiB stack. No verified user descriptors/CPL3 transition found.
- `kernel/core/native_elf_baremetal.cpp`: separate 128 KiB native app stack and allocated ELF image; synchronous `gx_main`, limited host calls and selected fault recording. Runs ring0 in the shared address space; stack separation/fault diagnostics are not sandboxing and do not contain arbitrary writes or infinite loops.
- `kernel/core/native_elf_call.asm`: AMD64 Microsoft ABI setup (RCX/RDX/R8), 16-byte stack alignment and shadow space. Native app precedent, not JS ABI.
- `sdk/include/guidexos/abi.h`, `sdk/include/guidexos/app.h`: `GX_ABI_NAME="guidexos-c-abi-v1"`, `GX_API_VERSION=0`, x86-64 `GX_CALL=ms_abi`. `gx_host_calls` supplies log, window/drawing/event calls, `exit`, package `file_read_all(path,buffer,uint32 size,outBytes)`, `file_exists`, `file_read(path,uint64 offset,buffer,uint32 size,outBytes)`, frame presentation and ticks to `gx_main(gx_app_context*)`.
- Native ELF reads are package-relative VFS/resource access. These definitions do not promise unrestricted `/Documents` or `/AppData`. The minimal source-buffer JS core needs no file/event/window service.

## 9. Execution model

| Model | Assessment | Current support |
| --- | --- | --- |
| A. Kernel-owned interpreter service | Simple caller backing; privileged failures share kernel fault domain. | Only for trusted/internal scripts, not untrusted content. |
| B. Dedicated scheduled kernel task | Separate stack and eventually scheduling/cancel, but still shared privileged memory absent address-space isolation. | Scheduler/context/TSS/preemption incomplete. Separate stack is not isolation. |
| C. CPL3 application/process | Appropriate fault boundary with private address space, user permissions and explicit host calls. | Recommended, but current GDT/process/context/fault sources do not establish it. |

Recommend **Model C** for untrusted Navigator content: dedicated guarded user stack and bounded arenas in an isolated user process, with validated explicit host calls. Prerequisites are real per-process address spaces/page permissions, CPL3 entry/return, per-thread kernel stack/TSS, user-pointer validation/copy, user-fault termination, scheduling/preemption/cancellation, and application lifecycle. A/B are not sandbox substitutes.

## 10. Gates and remaining work

| Gate | Result | Evidence/reason |
| --- | --- | --- |
| G0 Repository safety | PASS | Bundles and separate-disk recovery copy verified; remote documented; no destructive Git action. |
| G1 Portable source inventory | PASS | Six production units and inline closure identified; hosted facade/probe anchors distinguished. |
| G2 Capability contract | PASS | Supported, unsupported, hosted-only and unqualified paths separated above. |
| G3 Authentic platform analysis | PASS | Current process/context/interrupt/native ELF/SDK source reviewed. |
| G4 Execution ownership | PASS | Lifecycle and Model C recommendation defined; no claim of an existing guest owner. |
| G5 Runtime ABI | PARTIAL | Source-level C++ caller API identified/tested; no stable versioned C wrapper. |
| G6 Resource ownership | PARTIAL | Capacities/host measurements recorded; no byte-exact guest profile, minimum memory or accepted guest stack bound. |
| G7 Reentry and fault boundary | PASS | Single-entry/idle reset-destroy and typed rejection documented; OS limits explicit. |
| G8 Offline integration tests | PASS | Real-source JS139 harness passes 26/26; no kernel services simulated. |
| G9 Freestanding closure | PASS | JS133 AMD64 closure linked by GCC 15.2.0; 0 undefined symbols in object/archive; forbidden symbols and TLS/constructors absent; guest execution false. |
| G10 Hosted parity | PASS | Focused tests, both 123-lane matrices, hosted JS109/JS110, and the same seven-CSS-failure aggregate baseline all reproduced. |
| G11 Guest prerequisites | PASS | Missing isolation, scheduling, stack, ABI and allocator work ranked. |
| G12 Guest isolation | PASS | No QEMU, QAC reservation, guest run, kernel modification or release packaging. |

### Ranked prerequisites and JS140 scope

1. **P0: isolated process** — CPL3 transition, per-process virtual address spaces/page permissions, kernel stack/TSS, user memory validation and process-scoped fault termination.
2. **P0: scheduler/lifecycle** — context save/restore, timer preemption, safe exit, cancellation and never-yield policy.
3. **P1: stable JS C wrapper** — opaque realm, fixed-width errors/statuses, alignment/capacity query, caller arena descriptors, generation handles; run JS139 tests through the wrapper.
4. **P1: selected guest profile** — exact backing bytes/alignment and simultaneous buffers, target `.su`/guard tests, failure injection at each store/scratch boundary.
5. **P2: minimal app contract** — source/package input policy and only required host calls; separate package reads from user documents; then static artifact audit and separately authorized guest test plan.

JS138 hosted-only follow-ups: combined HostAdapter/JSON callback qualification; per-realm memory attribution; targeted JSON/HostAdapter allocation-failure injection; delayed-worker testing against actual font-store teardown. They are not direct prerequisites for isolated source-buffer portable execution. Any shared core defect found later becomes a prerequisite.

## 11. Offline qualification and artifact preservation

The JS139 harness compiles `lexer.cpp`, `ast.cpp`, `parser.cpp`, `value.cpp`, `environment.cpp`, `object_storage.cpp`, and `tests/navigator_javascript_js139_portable_contract_test.cpp` with GCC 15.2.0, C++17, `-Wall -Wextra -Werror -pedantic`, `-fno-exceptions`, `-fno-rtti`, and the freestanding frontend define. It tests primitive execution, ordinary/arrow functions, JSON parse/stringify, invalid source, unsupported preflight/no effects, call-depth capacity failure/recovery, callback reentry, generation invalidation, destroy and repeated lifecycle. **26/26**, child exit 0. The test adapter uses host vectors for backing allocation; it does not call kernel services or `RuntimeContext`.

| Qualification | Result |
| --- | --- |
| JS132 resource closure | 27/27 |
| JS133 shared reviver | 116/116 |
| JS133 callable reviver | 24/24 |
| JS134 guarded stack | PASS; pipeline high-water 14,856 B; parser 12,680 B; assignment stress 185,272 B; harness focused checks 4/4; child exit 0 |
| JS135 reentrant/stack-memory qualification | 40/40 across nine scenarios; child exits 0 |
| JS137 evaluator qualification | 16/16 across three scenarios; child exits 0 |
| JS138 ownership/stack qualification | 21/21 across three cases; child exits 0 |
| JS138 delayed-worker helper | 7/7; child exit 0 |
| JS139 portable lifecycle | 26/26; compile and run exit 0 |
| Complete direct JavaScript matrix | 123/123 unique lanes across six non-overlapping ranges; every child passed |
| Complete PowerShell wrapper matrix | 123/123; 0 failed wrappers and 0 nonzero child exits |
| Hosted JS109 and JS110 | Both page loads passed, both app and wrapper exits 0, both compositor-finished markers present; same production executable SHA-256 `DC1CEC690D66244F219C55ACAFA15D3E902FA68C5E398AD29B2F6ABB64D7CCD0` |
| Hosted Navigator aggregate | App exit 0; wrapper exit 1; 767/774 checks, same seven known CSS failures as JS135/JS138; compositor-finished marker present; no timeout |
| Production build | PASS; executable 9,533,674 B, SHA-256 `DC1CEC690D66244F219C55ACAFA15D3E902FA68C5E398AD29B2F6ABB64D7CCD0`, preserved outside repository |
| Pinned dependency profiles | STB v2.30 hash verified (`1F8C1B6B408F26E3B20CBFBBD4758AFB3DC9B837FF1E17C258928F406148A87C`); Mbed TLS 4.1.0 / TF-PSA Crypto 1.1.0 profile passed with three expected patches |
| JS133 AMD64 freestanding audit | PASS; component 438,685 B, SHA-256 `9390B42C85E89F6DEFB1E368CA400A19A3609DB04C3ADD3B025F9D8701D2A64F`; object/archive each 0 unresolved symbols; forbidden symbols and TLS/constructors absent |

The four root hosted state files matched the before-hosted snapshot after the runs: `desktop.json` SHA-256 `6F6F8A8874A3E858D808D8F0BF83AA92912723C827A39D39F4A601C41429DFE7`; `desktop.state` `916FB03B13B2103EDB0272F692DFA6B42E9E38B2008C16DD7D0929F50F04A03C`; `display-options.cfg` `441C6960552D6FC9665F04C946E7845BF252557D784D82A214BD8B6C206A8D04`; `window-bounds.cfg` `89B2A02DC3373AB6D7B1ABC83D1A7855482B529CF79EC4978D5DEE5EB9EC28A6`. All 42 protected fixture files matched their JS138 copies by SHA-256. The built server executable is retained under `production-build/` on E:; the repository-root executable and `.phase` are absent. Existing bundles/logs were preserved. No QEMU/QAC/guest run or kernel edit occurred.

**Readiness conclusion:** an in-tree C++ caller can provide bounded stores, scratch and execution arenas to the existing portable engine. It is not a stable external app ABI, and current guideXOS sources lack isolation and scheduling for untrusted scripts. JS139 qualifies a contract candidate and offline test surface, not guest readiness.
