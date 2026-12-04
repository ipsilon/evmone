// P-256 Montgomery multiplication: r = x·y·2⁻²⁵⁶ mod p, for x, y < p, result < p.
// Same ABI as kernel_ref.S.
//
// Montgomery multiplication with a 128-bit digit (CIOS outer loop, Koç, Acar, Kaliski,
// IEEE Micro 1996, with word size 2¹²⁸): two iterations of "add x·(y_{2j} + y_{2j+1}·2⁶⁴),
// then divide by 2¹²⁸". −p⁻¹ mod 2¹²⁸ = 1 + 2⁹⁶, so the 2-word quotient is
//   qa = a0,  qb = a1 + (qa << 32) mod 2⁶⁴,
// and with Q = qa + qb·2⁶⁴ (p = p3·2¹⁹² + 2⁹⁶ − 1):
//   A + Q·p = S − Q,  S = A + Q·2⁹⁶ + Q·p3·2¹⁹²,  S ≡ Q (mod 2¹²⁸),
// so the new accumulator is S >> 128, and words 0-1 of S are qa, qb themselves.
// Q·2⁹⁶ = [qa<<32, (qa>>32)|(qb<<32), qb>>32]·2⁶⁴ (disjoint bits: LEA = OR) uses CF,
// Q·p3 = (ha:la) + (hb:lb)·2⁶⁴ uses CF for ha, hb and OF for la, lb: two chains suffice.
// Bounds: after iteration 0, S >> 128 < (2³⁸⁴ + 2¹²⁸·p)/2¹²⁸ < 2²⁵⁷; the final u < 2p as for
// word-serial Montgomery. Every partial sum of nonnegative terms is ≤ its final value.

    .intel_syntax noprefix
    .section .rodata
    .p2align 3
.LC_P3: .quad 0xffffffff00000001

    .text
    .globl p256_mul_mont
    .type p256_mul_mont, @function
    .p2align 5
p256_mul_mont:
    // a0=r8 a1=r9 a2=r10 a3=r11 a4=rbx a5=rbp a6=r14, zero=r13, 32=r12, tmp=rax,rdi.
    push rbx
    push rbp
    push r12
    push r13
    push r14
    push rdi
    mov rcx, rdx
    mov r12d, 32

    xor r13d, r13d
    mov rdx, [rcx]
    mulx r9, r8, [rsi]
    mulx r10, rax, [rsi+8]
    adcx r9, rax
    mulx r11, rax, [rsi+16]
    adcx r10, rax
    mulx rbx, rax, [rsi+24]
    adcx r11, rax
    adcx rbx, r13

    mov rdx, [rcx+8]
    xor r13d, r13d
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
    adcx rbp, r13
    adox rbp, r13

    // Reduce 0: qa = r8, qb = r9. New accumulator: r10 r11 rbx rbp r14.
    mov rdx, [rip+.LC_P3]
    xor r14d, r14d
    xor r13d, r13d
    shlx rax, r8, r12
    adcx r9, rax                // qb
    shrx rax, r8, r12
    shlx rdi, r9, r12
    lea rax, [rax+rdi]
    adcx r10, rax
    mulx r8, rdi, r8            // ha:la
    shrx rax, r9, r12
    adcx r11, rax
    adox r11, rdi
    mulx r9, rdi, r9            // hb:lb
    adcx rbx, r8
    adox rbx, rdi
    adcx rbp, r9
    adox rbp, r13
    adcx r14, r13
    adox r14, r13

    // Row 2: accumulator r10 r11 rbx rbp r14 r8.
    mov rdx, [rcx+16]
    xor r8d, r8d
    mulx rdi, rax, [rsi]
    adcx r10, rax
    adox r11, rdi
    mulx rdi, rax, [rsi+8]
    adcx r11, rax
    adox rbx, rdi
    mulx rdi, rax, [rsi+16]
    adcx rbx, rax
    adox rbp, rdi
    mulx rdi, rax, [rsi+24]
    adcx rbp, rax
    adcx rdi, r8
    adox r14, rdi
    adox r8, r8

    // Row 3: accumulator r10 r11 rbx rbp r14 r8 r9.
    mov rdx, [rcx+24]
    xor r9d, r9d
    mulx rdi, rax, [rsi]
    adcx r11, rax
    adox rbx, rdi
    mulx rdi, rax, [rsi+8]
    adcx rbx, rax
    adox rbp, rdi
    mulx rdi, rax, [rsi+16]
    adcx rbp, rax
    adox r14, rdi
    mulx rdi, rax, [rsi+24]
    adcx r14, rax
    adcx rdi, r9
    adox r8, rdi
    adox r9, r9

    // Reduce 1: qa = r10, qb = r11. u = r9:r8:r14:rbp:rbx < 2p.
    mov rdx, [rip+.LC_P3]
    xor r13d, r13d
    shlx rax, r10, r12
    adcx r11, rax               // qb
    shrx rax, r10, r12
    shlx rdi, r11, r12
    lea rax, [rax+rdi]
    adcx rbx, rax
    mulx r10, rdi, r10          // ha:la
    shrx rax, r11, r12
    adcx rbp, rax
    adox rbp, rdi
    mulx r11, rdi, r11          // hb:lb
    adcx r14, r10
    adox r14, rdi
    adcx r8, r11
    adox r8, r13
    adcx r9, r13
    adox r9, r13

    mov edx, 0xffffffff
    mov rax, rbx
    sub rax, -1
    mov rcx, rbp
    sbb rcx, rdx
    mov rsi, r14
    sbb rsi, 0
    mov rdi, r8
    sbb rdi, [rip+.LC_P3]
    sbb r9, 0
    cmovnc rbx, rax
    cmovnc rbp, rcx
    cmovnc r14, rsi
    cmovnc r8, rdi
    pop rax
    mov [rax], rbx
    mov [rax+8], rbp
    mov [rax+16], r14
    mov [rax+24], r8
    pop r14
    pop r13
    pop r12
    pop rbp
    pop rbx
    ret
    .size p256_mul_mont, .-p256_mul_mont
    .section .note.GNU-stack,"",@progbits
