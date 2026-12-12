    .text
    .globl security3g_run_workload
    .type security3g_run_workload, @function
security3g_run_workload:
    # Microsoft x64 ABI: RCX is a result pointer and RDX is a capped pass
    # count. Each pass performs the original deterministic 8,000,000-step
    # computation. There are no calls, yields, or serial writes in the loop.
    .equ SECURITY3G_STACK_FRAME_BYTES, 128
    .equ SECURITY3G_RESULT_POINTER_OFFSET, 0
    .equ SECURITY3G_PASS_COUNT_OFFSET, 8
    .equ SECURITY3G_XMM6_SAVE_OFFSET, 16
    .equ SECURITY3G_YMM6_SAVE_OFFSET, 32
    .equ SECURITY3G_AVX_ENABLED_OFFSET, 64
    .equ SECURITY3G_MIDPOINT_CAPTURED_OFFSET, 68
    .equ SECURITY3G_PASS_INDEX_OFFSET, 72
    .equ SECURITY3G_CHECKSUM_ACCUMULATOR_OFFSET, 80
    .equ SECURITY3G_YMM6_PROOF_OFFSET, 96

    .equ SECURITY3G_RESULT_CHECKSUM_OFFSET, 0
    .equ SECURITY3G_RESULT_XMM6_OFFSET, 8
    .equ SECURITY3G_RESULT_XSTATE_MASK_OFFSET, 16
    .equ SECURITY3G_RESULT_ITERATIONS_OFFSET, 24
    .equ SECURITY3G_RESULT_IF_ENTRY_OFFSET, 32
    .equ SECURITY3G_RESULT_IF_MIDPOINT_OFFSET, 40
    .equ SECURITY3G_RESULT_IF_EXIT_OFFSET, 48
    .equ SECURITY3G_RESULT_TSC_START_OFFSET, 56
    .equ SECURITY3G_RESULT_TSC_END_OFFSET, 64
    .equ SECURITY3G_RESULT_GPR_MASK_OFFSET, 72
    .equ SECURITY3G_RESULT_BYTES, 80

    .if SECURITY3G_RESULT_GPR_MASK_OFFSET + 8 > SECURITY3G_RESULT_BYTES
    .error "SECURITY3G result fields exceed the result structure"
    .endif
    .if SECURITY3G_YMM6_PROOF_OFFSET + 32 > SECURITY3G_STACK_FRAME_BYTES
    .error "SECURITY3G YMM6 proof exceeds the private stack frame"
    .endif

    # Preserve the caller's complete AMD64 nonvolatile GPR set. The sentinels
    # below remain live through the non-yielding interval and prove that real
    # timer delivery and resumption preserve those registers.
    pushq %rbx
    pushq %rbp
    pushq %rsi
    pushq %rdi
    pushq %r12
    pushq %r13
    pushq %r14
    pushq %r15
    subq $SECURITY3G_STACK_FRAME_BYTES, %rsp
    movq %rcx, SECURITY3G_RESULT_POINTER_OFFSET(%rsp)
    movq %rdx, SECURITY3G_PASS_COUNT_OFFSET(%rsp)
    movl $0, SECURITY3G_MIDPOINT_CAPTURED_OFFSET(%rsp)

    # Preserve the app's XMM6/YMM6 state, then install the known proof marker.
    movdqu %xmm6, SECURITY3G_XMM6_SAVE_OFFSET(%rsp)
    xorl %r11d, %r11d
    movl $1, %eax
    cpuid
    andl $0x18000000, %ecx
    cmpl $0x18000000, %ecx
    jne .Lsecurity3g_no_avx
    xorl %ecx, %ecx
    xgetbv
    andl $6, %eax
    cmpl $6, %eax
    jne .Lsecurity3g_no_avx

    vmovdqu %ymm6, SECURITY3G_YMM6_SAVE_OFFSET(%rsp)
    vmovdqu .Lsecurity3g_xstate_marker(%rip), %ymm6
    movl $1, SECURITY3G_AVX_ENABLED_OFFSET(%rsp)
    jmp .Lsecurity3g_state_ready
.Lsecurity3g_no_avx:
    movabsq $0x5345435552495459, %r10
    movq %r10, %xmm6
    movl $0, SECURITY3G_AVX_ENABLED_OFFSET(%rsp)
.Lsecurity3g_state_ready:

    # Keep all nonvolatile sentinels live across the real timer interrupts.
    movabsq $0x1122334455667788, %rbx
    movabsq $0x2233445566778899, %rbp
    movabsq $0x33445566778899AA, %rsi
    movabsq $0x445566778899AABB, %rdi
    movabsq $0x5566778899AABBCC, %r12
    movabsq $0x66778899AABBCCDD, %r13
    movabsq $0x778899AABBCCDDEE, %r14
    movabsq $0x8899AABBCCDDEEFF, %r15

    pushfq
    popq %rax
    andq $0x200, %rax
    movq SECURITY3G_RESULT_POINTER_OFFSET(%rsp), %r11
    movq %rax, SECURITY3G_RESULT_IF_ENTRY_OFFSET(%r11)
    lfence
    rdtsc
    shlq $32, %rdx
    orq %rdx, %rax
    movq SECURITY3G_RESULT_POINTER_OFFSET(%rsp), %r11
    movq %rax, SECURITY3G_RESULT_TSC_START_OFFSET(%r11)

    movq $0, SECURITY3G_PASS_INDEX_OFFSET(%rsp)
    movq $0, SECURITY3G_CHECKSUM_ACCUMULATOR_OFFSET(%rsp)
.Lsecurity3g_outer:
    # For multiple passes, sample IF at the beginning of the middle pass. For
    # a single pass, the inner loop samples it at its halfway point.
    movq SECURITY3G_PASS_COUNT_OFFSET(%rsp), %r11
    cmpq $1, %r11
    je .Lsecurity3g_single_pass
    shrq $1, %r11
    cmpq SECURITY3G_PASS_INDEX_OFFSET(%rsp), %r11
    jne .Lsecurity3g_begin_pass
    jmp .Lsecurity3g_capture_midpoint
.Lsecurity3g_single_pass:
    cmpq $0, SECURITY3G_PASS_INDEX_OFFSET(%rsp)
    jne .Lsecurity3g_begin_pass
    jmp .Lsecurity3g_begin_pass
.Lsecurity3g_capture_midpoint:
    pushfq
    popq %rax
    andq $0x200, %rax
    movq SECURITY3G_RESULT_POINTER_OFFSET(%rsp), %r11
    movq %rax, SECURITY3G_RESULT_IF_MIDPOINT_OFFSET(%r11)
    movl $1, SECURITY3G_MIDPOINT_CAPTURED_OFFSET(%rsp)
.Lsecurity3g_begin_pass:
    movabsq $0x5333474E4F4E5949, %rax
    movabsq $0x9E3779B97F4A7C15, %r8
    movabsq $0xBF58476D1CE4E5B9, %r9
    xorq %rcx, %rcx
.Lsecurity3g_work:
    # Single-pass diagnostic configurations capture IF at the center of the
    # loop body; the default multi-pass case captures at the center pass.
    cmpq $1, SECURITY3G_PASS_COUNT_OFFSET(%rsp)
    jne .Lsecurity3g_work_body
    cmpl $0, SECURITY3G_MIDPOINT_CAPTURED_OFFSET(%rsp)
    jne .Lsecurity3g_work_body
    cmpq $4000000, %rcx
    jne .Lsecurity3g_work_body
    pushfq
    popq %rdx
    andq $0x200, %rdx
    movq SECURITY3G_RESULT_POINTER_OFFSET(%rsp), %r11
    movq %rdx, SECURITY3G_RESULT_IF_MIDPOINT_OFFSET(%r11)
    movl $1, SECURITY3G_MIDPOINT_CAPTURED_OFFSET(%rsp)
.Lsecurity3g_work_body:
    leaq (%rcx,%r8), %r11
    xorq %r11, %rax
    imulq %r9, %rax
    movq %rax, %rdx
    shrq $31, %rdx
    xorq %rdx, %rax
    movq %rax, %rdx
    shlq $13, %rax
    shrq $51, %rdx
    orq %rdx, %rax
    incq %rcx
    cmpq $8000000, %rcx
    jb .Lsecurity3g_work

    movq SECURITY3G_CHECKSUM_ACCUMULATOR_OFFSET(%rsp), %r11
    addq %rax, %r11
    movq %r11, SECURITY3G_CHECKSUM_ACCUMULATOR_OFFSET(%rsp)
    incq SECURITY3G_PASS_INDEX_OFFSET(%rsp)
    movq SECURITY3G_PASS_INDEX_OFFSET(%rsp), %r10
    cmpq SECURITY3G_PASS_COUNT_OFFSET(%rsp), %r10
    jb .Lsecurity3g_outer

    lfence
    rdtsc
    shlq $32, %rdx
    orq %rdx, %rax
    movq SECURITY3G_RESULT_POINTER_OFFSET(%rsp), %r11
    movq %rax, SECURITY3G_RESULT_TSC_END_OFFSET(%r11)
    pushfq
    popq %rax
    andq $0x200, %rax
    movq SECURITY3G_RESULT_POINTER_OFFSET(%rsp), %r11
    movq %rax, SECURITY3G_RESULT_IF_EXIT_OFFSET(%r11)
    movq SECURITY3G_CHECKSUM_ACCUMULATOR_OFFSET(%rsp), %rax
    movq %rax, SECURITY3G_RESULT_CHECKSUM_OFFSET(%r11)
    movq SECURITY3G_PASS_COUNT_OFFSET(%rsp), %r10
    imulq $8000000, %r10, %r10
    movq %r10, SECURITY3G_RESULT_ITERATIONS_OFFSET(%r11)
    movq %xmm6, %r10
    movq %r10, SECURITY3G_RESULT_XMM6_OFFSET(%r11)
    movl $1, SECURITY3G_RESULT_XSTATE_MASK_OFFSET(%r11)

    cmpl $0, SECURITY3G_AVX_ENABLED_OFFSET(%rsp)
    je .Lsecurity3g_check_gprs
    vmovdqu %ymm6, SECURITY3G_YMM6_PROOF_OFFSET(%rsp)
    movq SECURITY3G_YMM6_PROOF_OFFSET(%rsp), %r10
    movabsq $0x5345435552495459, %r11
    cmpq %r11, %r10
    jne .Lsecurity3g_check_gprs
    movq SECURITY3G_YMM6_PROOF_OFFSET + 8(%rsp), %r10
    movabsq $0xA5A55A5A11223344, %r11
    cmpq %r11, %r10
    jne .Lsecurity3g_check_gprs
    movq SECURITY3G_YMM6_PROOF_OFFSET + 16(%rsp), %r10
    movabsq $0x0123456789ABCDEF, %r11
    cmpq %r11, %r10
    jne .Lsecurity3g_check_gprs
    movq SECURITY3G_YMM6_PROOF_OFFSET + 24(%rsp), %r10
    movabsq $0xFEDCBA9876543210, %r11
    cmpq %r11, %r10
    jne .Lsecurity3g_check_gprs
    movq SECURITY3G_RESULT_POINTER_OFFSET(%rsp), %r11
    movl $3, SECURITY3G_RESULT_XSTATE_MASK_OFFSET(%r11)

.Lsecurity3g_check_gprs:
    xorl %r10d, %r10d
    movabsq $0x1122334455667788, %rax
    cmpq %rax, %rbx
    jne .Lgpr_rbp
    orl $1, %r10d
.Lgpr_rbp:
    movabsq $0x2233445566778899, %rax
    cmpq %rax, %rbp
    jne .Lgpr_rsi
    orl $2, %r10d
.Lgpr_rsi:
    movabsq $0x33445566778899AA, %rax
    cmpq %rax, %rsi
    jne .Lgpr_rdi
    orl $4, %r10d
.Lgpr_rdi:
    movabsq $0x445566778899AABB, %rax
    cmpq %rax, %rdi
    jne .Lgpr_r12
    orl $8, %r10d
.Lgpr_r12:
    movabsq $0x5566778899AABBCC, %rax
    cmpq %rax, %r12
    jne .Lgpr_r13
    orl $16, %r10d
.Lgpr_r13:
    movabsq $0x66778899AABBCCDD, %rax
    cmpq %rax, %r13
    jne .Lgpr_r14
    orl $32, %r10d
.Lgpr_r14:
    movabsq $0x778899AABBCCDDEE, %rax
    cmpq %rax, %r14
    jne .Lgpr_r15
    orl $64, %r10d
.Lgpr_r15:
    movabsq $0x8899AABBCCDDEEFF, %rax
    cmpq %rax, %r15
    jne .Lgpr_store
    orl $128, %r10d
.Lgpr_store:
    movq SECURITY3G_RESULT_POINTER_OFFSET(%rsp), %r11
    movl %r10d, SECURITY3G_RESULT_GPR_MASK_OFFSET(%r11)

    cmpl $0, SECURITY3G_AVX_ENABLED_OFFSET(%rsp)
    je .Lsecurity3g_restore
    vmovdqu SECURITY3G_YMM6_SAVE_OFFSET(%rsp), %ymm6
.Lsecurity3g_restore:
    movdqu SECURITY3G_XMM6_SAVE_OFFSET(%rsp), %xmm6
    addq $SECURITY3G_STACK_FRAME_BYTES, %rsp
    popq %r15
    popq %r14
    popq %r13
    popq %r12
    popq %rdi
    popq %rsi
    popq %rbp
    popq %rbx
    ret
    .size security3g_run_workload, .-security3g_run_workload

    # int security3g_run_rflags_probe(RflagsProbeResult* result,
    #                                 uint64_t iterations, uint32_t pattern)
    # Microsoft x64 ABI: RCX=result, RDX=iterations, R8D=pattern.
    # Patterns are produced by real 8-bit ADD operations:
    #   0xFF + 1 -> CF|PF|AF|ZF (0x55)
    #   0x7F + 1 -> AF|SF|OF (0x890)
    # The only instruction in the measured interval is LOOP, which does not
    # modify RFLAGS. No call, yield, arithmetic, comparison, or test occurs
    # between the final POPFQ and the immediate flag capture after LOOP.
    .equ RFLAGS_PROBE_ORIGINAL_OFFSET, 0
    .equ RFLAGS_PROBE_INITIAL_OFFSET, 8
    .equ RFLAGS_PROBE_FINAL_OFFSET, 16
    .equ RFLAGS_PROBE_RESTORED_OFFSET, 24
    .equ RFLAGS_PROBE_ITERATIONS_OFFSET, 32
    .equ RFLAGS_PROBE_REQUESTED_OFFSET, 40
    .equ RFLAGS_PROBE_PATTERN_OFFSET, 48
    .equ RFLAGS_PROBE_STATUS_OFFSET, 52

    .globl security3g_run_rflags_probe
    .type security3g_run_rflags_probe, @function
security3g_run_rflags_probe:
    movq %rcx, %r11
    movq %rdx, RFLAGS_PROBE_ITERATIONS_OFFSET(%r11)
    movl %r8d, RFLAGS_PROBE_PATTERN_OFFSET(%r11)
    movl $0, RFLAGS_PROBE_STATUS_OFFSET(%r11)
    pushfq
    popq %r9
    movq %r9, RFLAGS_PROBE_ORIGINAL_OFFSET(%r11)

    testq %rdx, %rdx
    jz .Lsecurity3g_rflags_invalid
    cmpq $1000000000, %rdx
    ja .Lsecurity3g_rflags_invalid
    movq %r9, %r10
    andq $0x200, %r10
    cmpq $0x200, %r10
    jne .Lsecurity3g_rflags_invalid
    movq %r9, %r10
    andq $0x500, %r10
    jne .Lsecurity3g_rflags_invalid

    cmpl $1, %r8d
    je .Lsecurity3g_rflags_pattern_one
    cmpl $2, %r8d
    je .Lsecurity3g_rflags_pattern_two
    jmp .Lsecurity3g_rflags_invalid

.Lsecurity3g_rflags_pattern_one:
    movq $0xFF, %rax
    addb $1, %al
    jmp .Lsecurity3g_rflags_capture_initial
.Lsecurity3g_rflags_pattern_two:
    movq $0x7F, %rax
    addb $1, %al

.Lsecurity3g_rflags_capture_initial:
    pushfq
    popq %r10
    movq %r10, RFLAGS_PROBE_INITIAL_OFFSET(%r11)
    cmpl $1, %r8d
    jne .Lsecurity3g_rflags_expected_two
    movq $0x55, %rax
    jmp .Lsecurity3g_rflags_check_initial
.Lsecurity3g_rflags_expected_two:
    movq $0x890, %rax
.Lsecurity3g_rflags_check_initial:
    movq %r10, %r9
    andq $0x8D5, %r9
    cmpq %rax, %r9
    jne .Lsecurity3g_rflags_invalid
    movq %rax, RFLAGS_PROBE_REQUESTED_OFFSET(%r11)

    # Comparisons above validated the actual pattern. Reapply the captured
    # complete flags value after setting RCX; POPFQ retains the saved IF, DF,
    # TF, IOPL, and all other read-only/privileged bits from entry.
    movq %rdx, %rcx
    pushq %r10
    popfq
    .globl security3g_rflags_loop_begin
security3g_rflags_loop_begin:
    loop security3g_rflags_loop_begin
    .globl security3g_rflags_loop_end
security3g_rflags_loop_end:
    pushfq
    popq %r10
    movq %r10, RFLAGS_PROBE_FINAL_OFFSET(%r11)
    movl $1, RFLAGS_PROBE_STATUS_OFFSET(%r11)

    # Restore the original complete readable flags value before returning to
    # ordinary C++. PUSH/POPFQ plus MOV/RET preserve the ABI's clear DF state.
    pushq RFLAGS_PROBE_ORIGINAL_OFFSET(%r11)
    popfq
    pushfq
    popq %r10
    movq %r10, RFLAGS_PROBE_RESTORED_OFFSET(%r11)
    movl $1, %eax
    ret

.Lsecurity3g_rflags_invalid:
    pushq RFLAGS_PROBE_ORIGINAL_OFFSET(%r11)
    popfq
    pushfq
    popq %r10
    movq %r10, RFLAGS_PROBE_RESTORED_OFFSET(%r11)
    movl $0, %eax
    ret
    .size security3g_run_rflags_probe, .-security3g_run_rflags_probe

    .section .rodata
    .p2align 5
.Lsecurity3g_xstate_marker:
    .quad 0x5345435552495459
    .quad 0xA5A55A5A11223344
    .quad 0x0123456789ABCDEF
    .quad 0xFEDCBA9876543210

    .section .note.GNU-stack,"",@progbits
