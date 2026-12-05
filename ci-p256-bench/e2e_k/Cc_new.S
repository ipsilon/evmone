    .intel_syntax noprefix
    .section .rodata
    .p2align 3
.LK0:
    .quad 0x100000000
.LK1:
    .quad 0xffffffff00000001
.LK2:
    .quad 0xffffffff
    .text
    .p2align 6
.Lplace_start:
    .globl p256_mul_mont
    .type p256_mul_mont,@function
p256_mul_mont:
    push rbp
    push r15
    push r14
    push r13
    push r12
    push rbx
    mov r8, rdx
    mov qword ptr [rsp - 0x8], rdi
    mov r15, qword ptr [rsi]
    mov r12, qword ptr [rsi + 0x8]
    mov r13, qword ptr [rsi + 0x10]
    mov rbp, qword ptr [rsi + 0x18]
    xor ebx, ebx
    mov rdx, qword ptr [r8]
    mulx rdi, r9, r15
    mulx rsi, r10, r12
    adcx rdi, r10
    mulx rcx, r10, r13
    adcx rsi, r10
    mulx r14, r10, rbp
    adcx rcx, r10
    adcx r14, rbx
    mov rdx, r9
    xor r9d, r9d
    mulx r11, r10, qword ptr [rip + .LK0]
    adcx rdi, r10
    adcx rsi, r11
    mulx r11, r10, qword ptr [rip + .LK1]
    adcx rcx, r10
    adcx r14, r11
    adcx rbx, r9
    mov rdx, qword ptr [r8 + 0x8]
    xor r9d, r9d
    mulx r11, r10, r15
    adcx rdi, r10
    adox rsi, r11
    mulx r11, r10, r12
    adcx rsi, r10
    adox rcx, r11
    mulx r11, r10, r13
    adcx rcx, r10
    adox r14, r11
    mulx r11, r10, rbp
    adcx r14, r10
    adcx r11, r9
    adox rbx, r11
    adox r9, r9
    mov rdx, rdi
    xor edi, edi
    mulx r11, r10, qword ptr [rip + .LK0]
    adcx rsi, r10
    adcx rcx, r11
    mulx r11, r10, qword ptr [rip + .LK1]
    adcx r14, r10
    adcx rbx, r11
    adcx r9, rdi
    mov rdx, qword ptr [r8 + 0x10]
    xor edi, edi
    mulx r11, r10, r15
    adcx rsi, r10
    adox rcx, r11
    mulx r11, r10, r12
    adcx rcx, r10
    adox r14, r11
    mulx r11, r10, r13
    adcx r14, r10
    adox rbx, r11
    mulx r11, r10, rbp
    adcx rbx, r10
    adcx r11, rdi
    adox r9, r11
    adox rdi, rdi
    mov rdx, rsi
    xor esi, esi
    mulx r11, r10, qword ptr [rip + .LK0]
    adcx rcx, r10
    adcx r14, r11
    mulx r11, r10, qword ptr [rip + .LK1]
    adcx rbx, r10
    adcx r9, r11
    adcx rdi, rsi
    mov rdx, qword ptr [r8 + 0x18]
    xor esi, esi
    mulx r11, r10, r15
    adcx rcx, r10
    adox r14, r11
    mulx r11, r10, r12
    adcx r14, r10
    adox rbx, r11
    mulx r11, r10, r13
    adcx rbx, r10
    adox r9, r11
    mulx r11, r10, rbp
    adcx r9, r10
    adcx r11, rsi
    adox rdi, r11
    adox rsi, rsi
    mov rdx, rcx
    mulx r11, r10, qword ptr [rip + .LK0]
    add r14, r10
    adc rbx, r11
    mulx r11, r10, qword ptr [rip + .LK1]
    adc r9, r10
    adc rdi, r11
    adc rsi, 0x0
    mov r10, r14
    sub r10, -0x1
    mov r11, rbx
    sbb r11, qword ptr [rip + .LK2]
    mov rax, r9
    sbb rax, 0x0
    mov rcx, rdi
    sbb rcx, qword ptr [rip + .LK1]
    sbb rsi, 0x0
    cmovae r14, r10
    cmovae rbx, r11
    cmovae r9, rax
    cmovae rdi, rcx
    mov rax, qword ptr [rsp - 0x8]
    mov qword ptr [rax], r14
    mov qword ptr [rax + 0x8], rbx
    mov qword ptr [rax + 0x10], r9
    mov qword ptr [rax + 0x18], rdi
    pop rbx
    pop r12
    pop r13
    pop r14
    pop r15
    pop rbp
    ret
    .size p256_mul_mont, .-p256_mul_mont
    .skip 1024 - (. - .Lplace_start), 0xcc
    .section .note.GNU-stack,"",@progbits
