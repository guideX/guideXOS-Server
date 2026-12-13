	.file	"recovery7_stack_probe.c"
	.text
	.p2align 4
	.globl	recovery7_large_fixed
	.def	recovery7_large_fixed;	.scl	2;	.type	32;	.endef
	.seh_proc	recovery7_large_fixed
recovery7_large_fixed:
	subq	$4096, %rsp
	.seh_stackalloc	4096
	orq	$0, (%rsp)
	subq	$4096, %rsp
	.seh_stackalloc	4096
	orq	$0, (%rsp)
	subq	$4096, %rsp
	.seh_stackalloc	4096
	orq	$0, (%rsp)
	subq	$8, %rsp
	.seh_stackalloc	8
	.seh_endprologue
	xorl	%eax, %eax
	.p2align 5
	.p2align 4
	.p2align 3
.L2:
	leal	(%rcx,%rax), %edx
	movb	%dl, (%rsp,%rax)
	addq	$257, %rax
	cmpq	$12336, %rax
	jne	.L2
	movzbl	(%rsp), %eax
	movzbl	4096(%rsp), %r8d
	movzbl	8192(%rsp), %ecx
	movzbl	12287(%rsp), %edx
	addl	%r8d, %eax
	addl	%ecx, %eax
	addl	%edx, %eax
	cltq
	addq	$12296, %rsp
	ret
	.seh_endproc
	.p2align 4
	.globl	recovery7_dynamic
	.def	recovery7_dynamic;	.scl	2;	.type	32;	.endef
	.seh_proc	recovery7_dynamic
recovery7_dynamic:
	pushq	%rbp
	.seh_pushreg	%rbp
	movq	%rsp, %rbp
	.seh_setframe	%rbp, 0
	.seh_endprologue
	leaq	15(%rcx), %rax
	movq	%rsp, %r8
	movq	%rax, %r9
	andq	$-4096, %r9
	subq	%r9, %r8
	cmpq	%r8, %rsp
	je	.L7
.L16:
	subq	$4096, %rsp
	orq	$0, 4088(%rsp)
	cmpq	%r8, %rsp
	jne	.L16
.L7:
	andl	$4080, %eax
	subq	%rax, %rsp
	testq	%rax, %rax
	jne	.L17
.L8:
	movq	%rsp, %r9
	xorl	%eax, %eax
	testq	%rcx, %rcx
	je	.L5
	.p2align 5
	.p2align 4
	.p2align 3
.L10:
	leaq	(%r9,%rax), %r8
	addq	$4096, %rax
	movb	%dl, (%r8)
	cmpq	%rcx, %rax
	jb	.L10
	leaq	-1(%r9,%rcx), %rax
	movb	$7, (%rax)
	movzbl	(%rax), %eax
.L5:
	movq	%rbp, %rsp
	popq	%rbp
	ret
	.p2align 4,,10
	.p2align 3
.L17:
	orq	$0, -8(%rsp,%rax)
	jmp	.L8
	.seh_endproc
	.p2align 4
	.globl	recovery7_callee
	.def	recovery7_callee;	.scl	2;	.type	32;	.endef
	.seh_proc	recovery7_callee
recovery7_callee:
	.seh_endprologue
	addq	40(%rsp), %r9
	addq	%r8, %r9
	addq	%rdx, %r9
	leaq	(%r9,%rcx), %rax
	ret
	.seh_endproc
	.p2align 4
	.globl	recovery7_abi_call
	.def	recovery7_abi_call;	.scl	2;	.type	32;	.endef
	.seh_proc	recovery7_abi_call
recovery7_abi_call:
	subq	$4096, %rsp
	.seh_stackalloc	4096
	orq	$0, (%rsp)
	subq	$4096, %rsp
	.seh_stackalloc	4096
	orq	$0, (%rsp)
	subq	$56, %rsp
	.seh_stackalloc	56
	.seh_endprologue
	leal	1(%rcx), %eax
	movb	%cl, 48(%rsp)
	leaq	1(%rcx), %rdx
	movb	%al, 4144(%rsp)
	leaq	4(%rcx), %rax
	leaq	3(%rcx), %r9
	movq	%rax, 32(%rsp)
	leaq	2(%rcx), %r8
	call	recovery7_callee
	movq	%rax, %rcx
	movzbl	48(%rsp), %eax
	movzbl	4144(%rsp), %edx
	addq	%rdx, %rax
	addq	%rcx, %rax
	addq	$8248, %rsp
	ret
	.seh_endproc
	.ident	"GCC: (MinGW-W64 x86_64-msvcrt-posix-seh, built by Brecht Sanders, r7) 15.2.0"
