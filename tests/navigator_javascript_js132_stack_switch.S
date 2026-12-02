.text
.globl gxos_js132_call_on_stack
.def gxos_js132_call_on_stack; .scl 2; .type 32; .endef
gxos_js132_call_on_stack:
    pushq %r12
    movq %rsp, %r12
    movq %rcx, %rax
    andq $-16, %rax
    subq $32, %rax
    leaq -8(%rax), %r10
    movq %r10, (%r9)
    movq %rax, %rsp
    movq %r8, %rcx
    call *%rdx
    movq %r12, %rsp
    popq %r12
    ret
