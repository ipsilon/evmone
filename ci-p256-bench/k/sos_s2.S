// P-256 Montgomery multiplication: r = x·y·2⁻²⁵⁶ mod p, for x, y < p, result < p.
// Same ABI as kernel_ref.S.
//
// SOS (separated operand scanning, Koç, Acar, Kaliski, IEEE Micro 1996): the full 512-bit
// product T = x·y first, then a P-256 specific reduction of all four words (see below):
// shifts for Q·2⁹⁶, MULX only for Q·p3 (20 MULX instead of 24). Only ADCX/ADOX in the
// chains: on Zen 3 plain ADD/ADC slow down the interleaved MULX stream.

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

    xor r14d, r14d
    mov rdx, [rcx]
    mulx r9, r8, [rsi]
    mulx r10, rax, [rsi+8]
    adcx r9, rax
    mulx r11, rax, [rsi+16]
    adcx r10, rax
    mulx rbx, rax, [rsi+24]
    adcx r11, rax
    adcx rbx, r14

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

    // Reduction (P-256 specific, all at once). With q = Q = T_lo·(−p⁻¹) mod 2²⁵⁶,
    //   T + Q·p = S − Q,  S = T + Q·2⁹⁶ + Q·p3·2¹⁹²  (p = p3·2¹⁹² + 2⁹⁶ − 1),
    // and S ≡ Q (mod 2²⁵⁶), so the low words of S are the q_i themselves and u = S >> 256.
    // Word k of S depends only on q_j for j < k, so q_k is read off as soon as word k is summed.
    // Q·2⁹⁶ = W·2⁶⁴, w_k = (q_{k−1} >> 32) | (q_k << 32) (disjoint bits: LEA = OR).
    // Chains: CF = W (words 1-5), OF = lo(q_i·p3) (words 3-6), then hi(q_i·p3) (words 4-7).
    // Each partial sum is ≤ S < 2⁵¹³, so word 8 never exceeds 1.
    mov ecx, 32
    mov rdx, [rip+.LC_P3]
    xor r14d, r14d
    shlx rax, r8, rcx
    adcx r9, rax                // q1
    mulx rsi, rdi, r8           // h0:l0
    adox r11, rdi
    shrx rax, r8, rcx
    shlx rdi, r9, rcx
    lea rax, [rax+rdi]          // w1
    adcx r10, rax               // q2
    mulx r8, rdi, r9            // h1:l1
    adox rbx, rdi
    shrx rax, r9, rcx
    shlx rdi, r10, rcx
    lea rax, [rax+rdi]          // w2
    adcx r11, rax               // q3
    mulx r9, rdi, r10           // h2:l2
    adox rbp, rdi
    shrx rax, r10, rcx
    shlx rdi, r11, rcx
    lea rax, [rax+rdi]          // w3
    adcx rbx, rax
    mulx r10, rdi, r11          // h3:l3
    adox r12, rdi
    shrx rax, r11, rcx          // w4
    adcx rbp, rax
    adcx r12, r14
    adcx r13, r14
    adox r13, r14
    mov r11d, 0
    adcx r11, r14
    adox r11, r14
    xor ecx, ecx
    adcx rbx, rsi
    adcx rbp, r8
    adcx r12, r9
    adcx r13, r10
    adcx r11, rcx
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
