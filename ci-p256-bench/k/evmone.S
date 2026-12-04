	.att_syntax
	.text
	.globl	p256_mul_mont                   # -- Begin function p256_mul_mont
	.prefalign	4, .Lfunc_end0, nop
	.type	p256_mul_mont,@function
p256_mul_mont:                          # @p256_mul_mont
# %bb.0:
	pushq	%r15
	pushq	%r14
	pushq	%r12
	pushq	%rbx
	movq	%rdi, %rax
	movups	(%rsi), %xmm0
	movaps	%xmm0, -40(%rsp)
	movups	16(%rsi), %xmm0
	movaps	%xmm0, -24(%rsp)
	movq	(%rdx), %rcx
	movq	8(%rdx), %r9
	movq	16(%rdx), %r8
	movq	24(%rdx), %rsi
	leaq	-40(%rsp), %r15
	movq	%rcx, %rdx
	#APP
	mulxq	(%r15), %r10, %r11
	mulxq	8(%r15), %r14, %rdi
	addq	%r14, %r11
	mulxq	16(%r15), %r14, %rcx
	adcq	%r14, %rdi
	mulxq	24(%r15), %r14, %rbx
	adcq	%r14, %rcx
	adcq	$0, %rbx
	#NO_APP
	xorl	%r14d, %r14d
	movq	%r10, %rdx
	#APP
	mulxq	_ZZN6evmone6crypto8p256_adx15reduce_row_p256ERmS2_S2_S2_S2_mE2K1(%rip), %r10, %r12
	addq	%r10, %r11
	adcq	%r12, %rdi
	mulxq	_ZZN6evmone6crypto8p256_adx15reduce_row_p256ERmS2_S2_S2_S2_mE2K3(%rip), %r10, %r12
	adcq	%r10, %rcx
	adcq	%r12, %rbx
	adcq	$0, %r14
	#NO_APP
	movq	%r9, %rdx
	#APP
	xorl	%r9d, %r9d
	mulxq	(%r15), %r10, %r12
	adcxq	%r10, %r11
	adoxq	%r12, %rdi
	mulxq	8(%r15), %r10, %r12
	adcxq	%r10, %rdi
	adoxq	%r12, %rcx
	mulxq	16(%r15), %r10, %r12
	adcxq	%r10, %rcx
	adoxq	%r12, %rbx
	mulxq	24(%r15), %r10, %r12
	adcxq	%r10, %rbx
	adcxq	%r9, %r12
	adoxq	%r12, %r14
	adoxq	%r9, %r9
	#NO_APP
	movq	%r11, %rdx
	#APP
	mulxq	_ZZN6evmone6crypto8p256_adx15reduce_row_p256ERmS2_S2_S2_S2_mE2K1(%rip), %r10, %r11
	addq	%r10, %rdi
	adcq	%r11, %rcx
	mulxq	_ZZN6evmone6crypto8p256_adx15reduce_row_p256ERmS2_S2_S2_S2_mE2K3(%rip), %r10, %r11
	adcq	%r10, %rbx
	adcq	%r11, %r14
	adcq	$0, %r9
	#NO_APP
	movq	%r8, %rdx
	#APP
	xorl	%r8d, %r8d
	mulxq	(%r15), %r10, %r11
	adcxq	%r10, %rdi
	adoxq	%r11, %rcx
	mulxq	8(%r15), %r10, %r11
	adcxq	%r10, %rcx
	adoxq	%r11, %rbx
	mulxq	16(%r15), %r10, %r11
	adcxq	%r10, %rbx
	adoxq	%r11, %r14
	mulxq	24(%r15), %r10, %r11
	adcxq	%r10, %r14
	adcxq	%r8, %r11
	adoxq	%r11, %r9
	adoxq	%r8, %r8
	#NO_APP
	movq	%rdi, %rdx
	#APP
	mulxq	_ZZN6evmone6crypto8p256_adx15reduce_row_p256ERmS2_S2_S2_S2_mE2K1(%rip), %rdi, %r10
	addq	%rdi, %rcx
	adcq	%r10, %rbx
	mulxq	_ZZN6evmone6crypto8p256_adx15reduce_row_p256ERmS2_S2_S2_S2_mE2K3(%rip), %rdi, %r10
	adcq	%rdi, %r14
	adcq	%r10, %r9
	adcq	$0, %r8
	#NO_APP
	movq	%rsi, %rdx
	#APP
	xorl	%r10d, %r10d
	mulxq	(%r15), %rsi, %rdi
	adcxq	%rsi, %rcx
	adoxq	%rdi, %rbx
	mulxq	8(%r15), %rsi, %rdi
	adcxq	%rsi, %rbx
	adoxq	%rdi, %r14
	mulxq	16(%r15), %rsi, %rdi
	adcxq	%rsi, %r14
	adoxq	%rdi, %r9
	mulxq	24(%r15), %rsi, %rdi
	adcxq	%rsi, %r9
	adcxq	%r10, %rdi
	adoxq	%rdi, %r8
	adoxq	%r10, %r10
	#NO_APP
	movq	%rcx, %rdx
	#APP
	mulxq	_ZZN6evmone6crypto8p256_adx15reduce_row_p256ERmS2_S2_S2_S2_mE2K1(%rip), %rcx, %rsi
	addq	%rcx, %rbx
	adcq	%rsi, %r14
	mulxq	_ZZN6evmone6crypto8p256_adx15reduce_row_p256ERmS2_S2_S2_S2_mE2K3(%rip), %rcx, %rsi
	adcq	%rcx, %r9
	adcq	%rsi, %r8
	adcq	$0, %r10
	#NO_APP
	leaq	_ZN6evmone6crypto16P256_FIELD_PRIMEE(%rip), %rcx
	#APP
	movq	%rbx, %rdx
	subq	(%rcx), %rdx
	movq	%r14, %rsi
	sbbq	8(%rcx), %rsi
	movq	%r9, %rdi
	sbbq	16(%rcx), %rdi
	movq	%r8, %r11
	sbbq	24(%rcx), %r11
	sbbq	$0, %r10
	cmovaeq	%rdx, %rbx
	cmovaeq	%rsi, %r14
	cmovaeq	%rdi, %r9
	cmovaeq	%r11, %r8
	#NO_APP
	movq	%rbx, (%rax)
	movq	%r14, 8(%rax)
	movq	%r9, 16(%rax)
	movq	%r8, 24(%rax)
	popq	%rbx
	popq	%r12
	popq	%r14
	popq	%r15
	retq
.Lfunc_end0:
	.size	p256_mul_mont, .Lfunc_end0-p256_mul_mont
                                        # -- End function
	.type	_ZN6evmone6crypto16P256_FIELD_PRIMEE,@object # @_ZN6evmone6crypto16P256_FIELD_PRIMEE
	.section	.rodata._ZN6evmone6crypto16P256_FIELD_PRIMEE,"aG",@progbits,_ZN6evmone6crypto16P256_FIELD_PRIMEE,comdat
	.weak	_ZN6evmone6crypto16P256_FIELD_PRIMEE
	.p2align	3, 0x0
_ZN6evmone6crypto16P256_FIELD_PRIMEE:
	.quad	-1                              # 0xffffffffffffffff
	.quad	4294967295                      # 0xffffffff
	.quad	0                               # 0x0
	.quad	-4294967295                     # 0xffffffff00000001
	.size	_ZN6evmone6crypto16P256_FIELD_PRIMEE, 32

	.type	_ZZN6evmone6crypto8p256_adx15reduce_row_p256ERmS2_S2_S2_S2_mE2K1,@object # @_ZZN6evmone6crypto8p256_adx15reduce_row_p256ERmS2_S2_S2_S2_mE2K1
	.section	.rodata._ZZN6evmone6crypto8p256_adx15reduce_row_p256ERmS2_S2_S2_S2_mE2K1,"aG",@progbits,_ZZN6evmone6crypto8p256_adx15reduce_row_p256ERmS2_S2_S2_S2_mE2K1,comdat
	.weak	_ZZN6evmone6crypto8p256_adx15reduce_row_p256ERmS2_S2_S2_S2_mE2K1
	.p2align	3, 0x0
_ZZN6evmone6crypto8p256_adx15reduce_row_p256ERmS2_S2_S2_S2_mE2K1:
	.quad	4294967296                      # 0x100000000
	.size	_ZZN6evmone6crypto8p256_adx15reduce_row_p256ERmS2_S2_S2_S2_mE2K1, 8

	.type	_ZZN6evmone6crypto8p256_adx15reduce_row_p256ERmS2_S2_S2_S2_mE2K3,@object # @_ZZN6evmone6crypto8p256_adx15reduce_row_p256ERmS2_S2_S2_S2_mE2K3
	.section	.rodata._ZZN6evmone6crypto8p256_adx15reduce_row_p256ERmS2_S2_S2_S2_mE2K3,"aG",@progbits,_ZZN6evmone6crypto8p256_adx15reduce_row_p256ERmS2_S2_S2_S2_mE2K3,comdat
	.weak	_ZZN6evmone6crypto8p256_adx15reduce_row_p256ERmS2_S2_S2_S2_mE2K3
	.p2align	3, 0x0
_ZZN6evmone6crypto8p256_adx15reduce_row_p256ERmS2_S2_S2_S2_mE2K3:
	.quad	-4294967295                     # 0xffffffff00000001
	.size	_ZZN6evmone6crypto8p256_adx15reduce_row_p256ERmS2_S2_S2_S2_mE2K3, 8

	.section	".note.GNU-stack","",@progbits
