// P-256 Montgomery multiplication, genome C-gx-XXXX-x (ga/gen.py).
    .intel_syntax noprefix
    .section .rodata
    .p2align 5
.LC_2P32: .quad 0x0000000100000000
.LC_P3: .quad 0xffffffff00000001
.LC_P1: .quad 0x00000000ffffffff
.LC_C1: .quad 0xffffffff00000000
.LC_C3: .quad 0x00000000fffffffe
.LC_ONE: .quad 1
.LC_M1: .quad -1

    .text
    .globl p256_mul_mont
    .type p256_mul_mont, @function
    .p2align 5
p256_mul_mont:
    push rbx
    push rbp
    push r12
    push r13
    push r14
    push r15
    push rdi
    mov rcx, rdx
    mov r12, [rsi+0]
    mov r13, [rsi+8]
    mov r14, [rsi+16]
    mov r15, [rsi+24]
    xor edi, edi
    mov rdx, [rcx]
    mulx r9, r8, r12
    mulx r10, rbx, r13
    adcx r9, rbx
    mulx rax, rbx, r14
    adcx r10, rbx
    mulx r11, rbx, r15
    adcx rax, rbx
    adcx r11, rdi
    // reduce X: q = r8
    mov rbx, r8
    shl rbx, 32
    mov rbp, r8
    shr rbp, 32
    mov rdx, r8
    sub rdx, rbx
    sbb r8, rbp
    xor esi, esi
    adcx r9, rbx
    adcx r10, rbp
    adcx rax, rdx
    adcx r11, r8
    adcx rdi, rsi
    mov rdx, [rcx+8]
    xor r8d, r8d
    mulx rbp, rbx, r12
    adcx r9, rbx
    adox r10, rbp
    mulx rbp, rbx, r13
    adcx r10, rbx
    adox rax, rbp
    mulx rbp, rbx, r14
    adcx rax, rbx
    adox r11, rbp
    mulx rbp, rbx, r15
    adcx r11, rbx
    adcx rbp, r8
    adox rdi, rbp
    adox r8, r8
    // reduce X: q = r9
    mov rbx, r9
    shl rbx, 32
    mov rbp, r9
    shr rbp, 32
    mov rdx, r9
    sub rdx, rbx
    sbb r9, rbp
    adcx r10, rbx
    adcx rax, rbp
    adcx r11, rdx
    adcx rdi, r9
    adcx r8, rsi
    mov rdx, [rcx+16]
    xor r9d, r9d
    mulx rbp, rbx, r12
    adcx r10, rbx
    adox rax, rbp
    mulx rbp, rbx, r13
    adcx rax, rbx
    adox r11, rbp
    mulx rbp, rbx, r14
    adcx r11, rbx
    adox rdi, rbp
    mulx rbp, rbx, r15
    adcx rdi, rbx
    adcx rbp, r9
    adox r8, rbp
    adox r9, r9
    // reduce X: q = r10
    mov rbx, r10
    shl rbx, 32
    mov rbp, r10
    shr rbp, 32
    mov rdx, r10
    sub rdx, rbx
    sbb r10, rbp
    adcx rax, rbx
    adcx r11, rbp
    adcx rdi, rdx
    adcx r8, r10
    adcx r9, rsi
    mov rdx, [rcx+24]
    xor r10d, r10d
    mulx rbp, rbx, r12
    adcx rax, rbx
    adox r11, rbp
    mulx rbp, rbx, r13
    adcx r11, rbx
    adox rdi, rbp
    mulx rbp, rbx, r14
    adcx rdi, rbx
    adox r8, rbp
    mulx rbp, rbx, r15
    adcx r8, rbx
    adcx rbp, r10
    adox r9, rbp
    adox r10, r10
    // reduce X: q = rax
    mov rbx, rax
    shl rbx, 32
    mov rbp, rax
    shr rbp, 32
    mov rdx, rax
    sub rdx, rbx
    sbb rax, rbp
    adcx r11, rbx
    adcx rdi, rbp
    adcx r8, rdx
    adcx r9, rax
    adcx r10, rsi
    // final subtraction
    mov rbx, r11
    mov rbp, rdi
    mov rcx, r8
    mov rsi, r9
    adcx rbx, [rip+.LC_ONE]
    adcx rbp, [rip+.LC_C1]
    adcx rcx, [rip+.LC_M1]
    adcx rsi, [rip+.LC_C3]
    adcx r10, [rip+.LC_M1]
    cmovc r11, rbx
    cmovc rdi, rbp
    cmovc r8, rcx
    cmovc r9, rsi
    pop rax
    mov [rax], r11
    mov [rax+8], rdi
    mov [rax+16], r8
    mov [rax+24], r9
    pop r15
    pop r14
    pop r13
    pop r12
    pop rbp
    pop rbx
    ret
    .size p256_mul_mont, .-p256_mul_mont
    .section .note.GNU-stack,"",@progbits
