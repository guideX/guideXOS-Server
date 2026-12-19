# RECOVERY8R3 normal stack

**Outcome B for the complete production bound.** The guarded parser/compiler
front end has conditional graph bounds. Production execution remains disabled,
and there is no production authorized launcher or enabled VM path to bound.

## Evidence and scope

The RECOVERY8R2 MinGW GCC 15.2 Win64 reports are preserved under
`evidence/recovery8r2/stack/opt-in`. The parser, compiler, allocator, lexer,
VM and relevant kernel source are unchanged from that checkpoint. The
`preserved-win64-frontend-audit.json` results use those reports. They are
historical compiler output, not a new MinGW build.

A fresh GCC 14.2 Linux ELF build of 20 selected translation units used
Microsoft x64 calling convention (`-mabi=ms`), freestanding, O2, large
model, no red zone or SIMD, and the integration defines. Its exact commands,
compiler targets, dependency hashes and report hashes are recorded in
`evidence/recovery8r3/linux-gcc/manifest.json`. This target differs from
MinGW PE, its predefined macros and some ABI/compiler lowering. It supplies
comparison evidence only. It cannot replace the production build.

| Root | Preserved Win64 graph | Fresh Linux comparison |
| --- | ---: | ---: |
| Owned parse | 137,568 bytes | 141,712 bytes |
| Owned compile | 90,128 bytes | 94,288 bytes |
| Owned AST disposal | 384 bytes | 384 bytes |
| Lexer initialization | 72 bytes | 72 bytes |

These are conditional upper estimates for individual roots, including
64 bytes of additional allowance per activation. They are not a bound on
an entire invocation. The allowance covers 32 bytes of shadow space, the
return slot and alignment padding with extra headroom. Compiler-reported
static frames are counted in full, including any space already accounted
for by the compiler. Stack-switch entry additionally consumes 32 bytes
of shadow space and an 8-byte return slot after switching to an aligned
top. The saved R12 is on the originating stack.

## Recursion argument

The parser clause and expression entry functions each acquire a shared
nesting charge before recursive work and release it on exit. The limit
is 128. One additional entry may reject before acquiring a charge, so
129 active frames per entry is conservative. DO and SELECT also charge
the same counter. The expression call helper and clause-list helper can
remain active between charged entries.

The compiler expression and clause-list entries each check a separate
128-level counter, increment before recursive work, and decrement on
exit. One rejecting activation is included for each. Validation before
the increment and failure paths must remain nonrecursive with respect
to the same entry. Source hashes in the reviewed caps lock these
assumptions to the reviewed implementation.

The analyzer forms strongly connected components from GCC call edges.
Removing the capped vertices must leave an acyclic graph. On an active
call chain, uncapped vertices can occur at most once between capped
activations. It therefore charges every uncapped frame in the component
for each possible segment, then adds the capped frame costs. The longest
path through the component graph gives a conservative conditional estimate.
It includes intermediate helpers and rejecting activations. Unknown or
nonstatic frames, indirect placeholders and uncapped cycles fail closed.
Graph edges can include tail calls, which are charged as ordinary calls.

## Remaining limits

GCC call graphs require review against object code and linker resolution.
The 64-byte allowance assumes compiler-reported frames include fixed
outgoing argument areas. Assembly, asynchronous entry, stack-switch
continuations and the launch wrapper require separate accounting. The
production build has no authorized launcher and the qualified compile
launcher is test-only. The VM entry currently returns a resource-limit
status in the kernel profile. Enabling execution would require a new
analysis of VM, INTERPRET, service callbacks, VFS, output, input, clock,
and ADDRESS dispatch with source-enforced target contracts.

The conditional front-end roots do not establish a certified margin
against 1 MiB. There is no full normal-stack maximum or production
margin to report.

## Reproduction

From the repository root, using Python 3 and GCC for the comparison:

```sh
python3 tests/test_rexx_stack_audit.py
python3 tools/collect_rexx_stack_linux.py --output /tmp/rexx-stack-new
python3 tools/rexx_stack_audit.py \
  --reports /tmp/rexx-stack-new/reports \
  --manifest /tmp/rexx-stack-new/manifest.json \
  --caps docs/rexx/evidence/recovery8r3/reviewed-caps.json
```

For production evidence, use a clean isolated Windows worktree with the
pinned MinGW toolchain and Mbed TLS profile. Build the actual AMD64
kernel with `REXX_INTEGRATION=1`, a fresh `BUILD_DIR`, and
`EXTRA_CFLAGS=-fstack-usage -fcallgraph-info=su`. Preserve the full
commands, compiler version, source/dependency hashes, linked disassembly
and reports. Run the analyzer on the resulting object directory with
the reviewed caps. Verify all reachable symbols and ABI assumptions
against that linked image before making a production claim.
