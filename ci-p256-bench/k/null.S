    .intel_syntax noprefix
    .text
    .globl p256_mul_mont
    .type p256_mul_mont, @function
    .p2align 5
p256_mul_mont:
    mov rax, rdi
    mov rcx, [rsi]
    mov r8, [rsi+8]
    mov r9, [rsi+16]
    mov r10, [rsi+24]
    mov [rax], rcx
    mov [rax+8], r8
    mov [rax+16], r9
    mov [rax+24], r10
    ret
    .size p256_mul_mont, .-p256_mul_mont
    .section .note.GNU-stack,"",@progbits
