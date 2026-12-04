// P-256 Montgomery multiplication: r = x·y·2⁻²⁵⁶ mod p, for x, y < p, result < p.
// Same ABI as kernel_ref.S.
//
// SOS (separated operand scanning, Koç, Acar, Kaliski, IEEE Micro 1996): the full 512-bit
// product T = x·y first, then a P-256 specific reduction of all four words (see below):
// shifts for Q·2⁹⁶, MULX only for Q·p3 (20 MULX instead of 24). Only ADCX/ADOX in the
// chains: on Zen 3 plain ADD/ADC slow down the interleaved MULX stream. x is loaded into
// registers once (MULX memory operands are slow right after the previous call stored x).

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
    // T: t0=r8 t1=r9 t2=r10 t3=r11 t4=rbx t5=rbp t6=rsi t7=rcx; x = r12-r15; tmp = rax, rdi.
    // Each row's new top word is zeroed first and doubles as the zero operand.
    push rbx
    push rbp
    push r12
    push r13
    push r14
    push r15
    push rdi
    mov rcx, rdx
    mov r12, [rsi]
    mov r13, [rsi+8]
    mov r14, [rsi+16]
    mov r15, [rsi+24]

    xor ebx, ebx
    mov rdx, [rcx]
    mulx r9, r8, r12
    mulx r10, rax, r13
    adcx r9, rax
    mulx r11, rax, r14
    adcx r10, rax
    mulx rdi, rax, r15
    adcx r11, rax
    adcx rbx, rdi

    // Rows 1-3: the top word = hi + CF + OF cannot overflow (x·y_{0..i} < 2^(256+64(i+1))).
    xor ebp, ebp
    mov rdx, [rcx+8]
    mulx rdi, rax, r12
    adcx r9, rax
    adox r10, rdi
    mulx rdi, rax, r13
    adcx r10, rax
    adox r11, rdi
    mulx rdi, rax, r14
    adcx r11, rax
    adox rbx, rdi
    mulx rdi, rax, r15
    adcx rbx, rax
    adcx rdi, rbp
    adox rbp, rdi

    xor esi, esi
    mov rdx, [rcx+16]
    mulx rdi, rax, r12
    adcx r10, rax
    adox r11, rdi
    mulx rdi, rax, r13
    adcx r11, rax
    adox rbx, rdi
    mulx rdi, rax, r14
    adcx rbx, rax
    adox rbp, rdi
    mulx rdi, rax, r15
    adcx rbp, rax
    adcx rdi, rsi
    adox rsi, rdi

    mov rdx, [rcx+24]
    xor ecx, ecx
    mulx rdi, rax, r12
    adcx r11, rax
    adox rbx, rdi
    mulx rdi, rax, r13
    adcx rbx, rax
    adox rbp, rdi
    mulx rdi, rax, r14
    adcx rbp, rax
    adox rsi, rdi
    mulx rdi, rax, r15
    adcx rsi, rax
    adcx rdi, rcx
    adox rcx, rdi

    // Reduction (P-256 specific, all four words at once). With Q = T_lo·(−p⁻¹) mod 2²⁵⁶,
    //   T + Q·p = S − Q,  S = T + Q·2⁹⁶ + Q·p3·2¹⁹²  (p = p3·2¹⁹² + 2⁹⁶ − 1),
    // and S ≡ Q (mod 2²⁵⁶): the low words of S are the q_i themselves and u = S >> 256.
    // Word k of S depends only on q_j for j < k, so q_k is read off as soon as word k is summed.
    // Q·2⁹⁶ = W·2⁶⁴ with w_k = (q_{k−1} >> 32) | (q_k << 32) (disjoint bits: LEA = OR).
    // Chains: CF = W (words 1-5), OF = lo(q_i·p3) (words 3-6), then hi(q_i·p3) (words 4-7).
    // Each partial sum is ≤ S < 2⁵¹³, so word 8 never exceeds 1.
    xor r14d, r14d
    mov r12d, 0
    mov rdx, r8
    mulx rdi, rax, [rip+.LC_2P32]   // q0·2³²
    adcx r9, rax                    // q1
    mulx r13, rax, [rip+.LC_P3]     // h0:l0
    adox r11, rax
    mov rdx, r9
    mulx r8, rax, [rip+.LC_2P32]
    lea rax, [rax+rdi]              // w1
    adcx r10, rax                   // q2
    mulx r9, rax, [rip+.LC_P3]      // h1:l1
    adox rbx, rax
    mov rdx, r10
    mulx rdi, rax, [rip+.LC_2P32]
    lea rax, [rax+r8]               // w2
    adcx r11, rax                   // q3
    mulx r10, rax, [rip+.LC_P3]     // h2:l2
    adox rbp, rax
    mov rdx, r11
    mulx r8, rax, [rip+.LC_2P32]
    lea rax, [rax+rdi]              // w3
    adcx rbx, rax
    mulx r11, rax, [rip+.LC_P3]     // h3:l3
    adox rsi, rax
    adcx rbp, r8                    // w4
    adcx rsi, r14
    adcx rcx, r14
    adox rcx, r14
    adcx r12, r14
    adox r12, r14
    xor r15d, r15d
    adcx rbx, r13
    adcx rbp, r9
    adcx rsi, r10
    adcx rcx, r11
    adcx r12, r15
    // u = r12:rcx:rsi:rbp:rbx < 2p.

    mov edx, 0xffffffff
    mov rax, rbx
    sub rax, -1
    mov r8, rbp
    sbb r8, rdx
    mov r9, rsi
    sbb r9, 0
    mov rdi, rcx
    sbb rdi, [rip+.LC_P3]
    sbb r12, 0
    cmovnc rbx, rax
    cmovnc rbp, r8
    cmovnc rsi, r9
    cmovnc rcx, rdi
    pop rax
    mov [rax], rbx
    mov [rax+8], rbp
    mov [rax+16], rsi
    mov [rax+24], rcx
    pop r15
    pop r14
    pop r13
    pop r12
    pop rbp
    pop rbx
    ret
    .size p256_mul_mont, .-p256_mul_mont
    .section .note.GNU-stack,"",@progbits
