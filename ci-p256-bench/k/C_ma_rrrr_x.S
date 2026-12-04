// P-256 Montgomery multiplication, genome C-ma-rrrr-x (ga/gen.py).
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
    // reduce r: q = r8
    mov rdx, r8
    mulx rbp, rbx, [rip+.LC_2P32]
    add r9, rbx
    adc r10, rbp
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
    // reduce r: q = r9
    mov rdx, r9
    mulx rbp, rbx, [rip+.LC_2P32]
    add r10, rbx
    adc rax, rbp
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
    // reduce r: q = r10
    mov rdx, r10
    mulx rbp, rbx, [rip+.LC_2P32]
    add rax, rbx
    adc r11, rbp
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
    // reduce r: q = rax
    mov rdx, rax
    mulx rbp, rbx, [rip+.LC_2P32]
    add r11, rbx
    adc rdi, rbp
    mulx rbp, rbx, [rip+.LC_P3]
    adc r8, rbx
    adc r9, rbp
    adc r10, 0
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
    pop rbp
    pop rbx
    ret
    .size p256_mul_mont, .-p256_mul_mont
    .section .note.GNU-stack,"",@progbits
