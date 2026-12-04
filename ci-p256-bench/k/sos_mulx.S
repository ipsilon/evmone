// P-256 Montgomery multiplication: r = x·y·2⁻²⁵⁶ mod p, for x, y < p, result < p.
// Same ABI as kernel_ref.S.
//
// SOS (separated operand scanning, Koç, Acar, Kaliski, "Analyzing and comparing Montgomery
// multiplication algorithms", IEEE Micro 1996): the full 512-bit product T = x·y first
// (row-wise, MULX with ADCX/ADOX), then the word-serial Montgomery reduction of T with the
// reference's MULX steps (q = t_i, add q·2³² to words i+1..i+2 and q·p3 to words i+3..i+4).
// Instead of propagating each step's carry to word 8, it is kept in z_i and added to the
// next step's hi(q·p3) at the same word: hi(q·p3) ≤ 2⁶⁴ − 2³², so + z_i cannot overflow.

    .intel_syntax noprefix
    .section .rodata
    .p2align 3
.LC_2P32: .quad 0x0000000100000000
.LC_P3: .quad 0xffffffff00000001

    .text
    .globl p256_mul_mont
    .type p256_mul_mont, @function
    .p2align 5
p256_mul_mont:
    // T: t0=r8 t1=r9 t2=r10 t3=r11 t4=rbx t5=rbp t6=r12 t7=r13, zero=r14.
    push rbx
    push rbp
    push r12
    push r13
    push r14
    push rdi
    mov rcx, rdx

    mov rdx, [rcx]
    mulx r9, r8, [rsi]
    mulx r10, rax, [rsi+8]
    add r9, rax
    mulx r11, rax, [rsi+16]
    adc r10, rax
    mulx rbx, rax, [rsi+24]
    adc r11, rax
    adc rbx, 0

    // Rows 1-3: the top word = hi + CF + OF cannot overflow (x·y_{0..i} < 2^(256+64(i+1))).
    mov rdx, [rcx+8]
    xor r14d, r14d
    mulx rdi, rax, [rsi]
    adcx r9, rax
    adox r10, rdi
    mulx rdi, rax, [rsi+8]
    adcx r10, rax
    adox r11, rdi
    mulx rdi, rax, [rsi+16]
    adcx r11, rax
    adox rbx, rdi
    mulx rbp, rax, [rsi+24]
    adcx rbx, rax
    adcx rbp, r14
    adox rbp, r14

    mov rdx, [rcx+16]
    xor r14d, r14d
    mulx rdi, rax, [rsi]
    adcx r10, rax
    adox r11, rdi
    mulx rdi, rax, [rsi+8]
    adcx r11, rax
    adox rbx, rdi
    mulx rdi, rax, [rsi+16]
    adcx rbx, rax
    adox rbp, rdi
    mulx r12, rax, [rsi+24]
    adcx rbp, rax
    adcx r12, r14
    adox r12, r14

    mov rdx, [rcx+24]
    xor r14d, r14d
    mulx rdi, rax, [rsi]
    adcx r11, rax
    adox rbx, rdi
    mulx rdi, rax, [rsi+8]
    adcx rbx, rax
    adox rbp, rdi
    mulx rdi, rax, [rsi+16]
    adcx rbp, rax
    adox r12, rdi
    mulx r13, rax, [rsi+24]
    adcx r12, rax
    adcx r13, r14
    adox r13, r14

    // Reduction step i: q = t_i; words i+1..i+4 += q·2³², q·p3; z_i = carry out of word i+4.
    mov rdx, r8
    mulx rcx, rax, [rip+.LC_2P32]
    mulx rsi, rdi, [rip+.LC_P3]
    xor r8d, r8d
    add r9, rax
    adc r10, rcx
    adc r11, rdi
    adc rbx, rsi
    adc r8, 0

    mov rdx, r9
    mulx rcx, rax, [rip+.LC_2P32]
    mulx rsi, rdi, [rip+.LC_P3]
    xor r9d, r9d
    add rsi, r8
    add r10, rax
    adc r11, rcx
    adc rbx, rdi
    adc rbp, rsi
    adc r9, 0

    mov rdx, r10
    mulx rcx, rax, [rip+.LC_2P32]
    mulx rsi, rdi, [rip+.LC_P3]
    xor r10d, r10d
    add rsi, r9
    add r11, rax
    adc rbx, rcx
    adc rbp, rdi
    adc r12, rsi
    adc r10, 0

    mov rdx, r11
    mulx rcx, rax, [rip+.LC_2P32]
    mulx rsi, rdi, [rip+.LC_P3]
    xor r11d, r11d
    add rsi, r10
    add rbx, rax
    adc rbp, rcx
    adc r12, rdi
    adc r13, rsi
    adc r11, 0
    // u = r11:r13:r12:rbp:rbx < 2p.

    mov edx, 0xffffffff
    mov rax, rbx
    sub rax, -1
    mov rcx, rbp
    sbb rcx, rdx
    mov rsi, r12
    sbb rsi, 0
    mov rdi, r13
    sbb rdi, [rip+.LC_P3]
    sbb r11, 0
    cmovnc rbx, rax
    cmovnc rbp, rcx
    cmovnc r12, rsi
    cmovnc r13, rdi
    pop rax
    mov [rax], rbx
    mov [rax+8], rbp
    mov [rax+16], r12
    mov [rax+24], r13
    pop r14
    pop r13
    pop r12
    pop rbp
    pop rbx
    ret
    .size p256_mul_mont, .-p256_mul_mont
    .section .note.GNU-stack,"",@progbits
