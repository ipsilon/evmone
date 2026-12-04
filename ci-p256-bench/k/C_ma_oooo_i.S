// P-256 Montgomery multiplication, genome C-ma-oooo-i (ga/gen.py).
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
    push rdi
    mov rcx, rdx
    mov rdx, [rcx]
    mulx r9, r8, [rsi+0]
    mulx r10, rbx, [rsi+8]
    add r9, rbx
    mulx rax, rbx, [rsi+16]
    adc r10, rbx
    mulx r11, rbx, [rsi+24]
    adc rax, rbx
    adc r11, 0
    xor edi, edi
    // reduce o: q = r8
    mov rbx, r8
    shl rbx, 32
    mov rbp, r8
    shr rbp, 32
    add r9, rbx
    adc r10, rbp
    mov rdx, r8
    mulx rbp, rbx, [rip+.LC_P3]
    adc rax, rbx
    adc r11, rbp
    adc rdi, 0
    mov rdx, [rcx+8]
    xor r8d, r8d
    mulx rbp, rbx, [rsi+0]
    adcx r9, rbx
    adox r10, rbp
    mulx rbp, rbx, [rsi+8]
    adcx r10, rbx
    adox rax, rbp
    mulx rbp, rbx, [rsi+16]
    adcx rax, rbx
    adox r11, rbp
    mulx rbp, rbx, [rsi+24]
    adcx r11, rbx
    adcx rbp, r8
    adox rdi, rbp
    adox r8, r8
    // reduce o: q = r9
    mov rbx, r9
    shl rbx, 32
    mov rbp, r9
    shr rbp, 32
    add r10, rbx
    adc rax, rbp
    mov rdx, r9
    mulx rbp, rbx, [rip+.LC_P3]
    adc r11, rbx
    adc rdi, rbp
    adc r8, 0
    mov rdx, [rcx+16]
    xor r9d, r9d
    mulx rbp, rbx, [rsi+0]
    adcx r10, rbx
    adox rax, rbp
    mulx rbp, rbx, [rsi+8]
    adcx rax, rbx
    adox r11, rbp
    mulx rbp, rbx, [rsi+16]
    adcx r11, rbx
    adox rdi, rbp
    mulx rbp, rbx, [rsi+24]
    adcx rdi, rbx
    adcx rbp, r9
    adox r8, rbp
    adox r9, r9
    // reduce o: q = r10
    mov rbx, r10
    shl rbx, 32
    mov rbp, r10
    shr rbp, 32
    add rax, rbx
    adc r11, rbp
    mov rdx, r10
    mulx rbp, rbx, [rip+.LC_P3]
    adc rdi, rbx
    adc r8, rbp
    adc r9, 0
    mov rdx, [rcx+24]
    xor r10d, r10d
    mulx rbp, rbx, [rsi+0]
    adcx rax, rbx
    adox r11, rbp
    mulx rbp, rbx, [rsi+8]
    adcx r11, rbx
    adox rdi, rbp
    mulx rbp, rbx, [rsi+16]
    adcx rdi, rbx
    adox r8, rbp
    mulx rbp, rbx, [rsi+24]
    adcx r8, rbx
    adcx rbp, r10
    adox r9, rbp
    adox r10, r10
    // reduce o: q = rax
    mov rbx, rax
    shl rbx, 32
    mov rbp, rax
    shr rbp, 32
    add r11, rbx
    adc rdi, rbp
    mov rdx, rax
    mulx rbp, rbx, [rip+.LC_P3]
    adc r8, rbx
    adc r9, rbp
    adc r10, 0
    // final subtraction
    mov edx, 0xffffffff
    mov rbx, r11
    sub rbx, -1
    mov rbp, rdi
    sbb rbp, rdx
    mov rcx, r8
    sbb rcx, 0
    mov rsi, r9
    sbb rsi, [rip+.LC_P3]
    sbb r10, 0
    cmovnc r11, rbx
    cmovnc rdi, rbp
    cmovnc r8, rcx
    cmovnc r9, rsi
    pop rax
    mov [rax], r11
    mov [rax+8], rdi
    mov [rax+16], r8
    mov [rax+24], r9
    pop rbp
    pop rbx
    ret
    .size p256_mul_mont, .-p256_mul_mont
    .section .note.GNU-stack,"",@progbits
