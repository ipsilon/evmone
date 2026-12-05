// P-256 Montgomery multiplication, genome S-xe-aa (ga/gen_sos.py from algo/sos_xe.S).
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
.LC_P1: .quad 0x00000000ffffffff
.LC_C1: .quad 0xffffffff00000000
.LC_C3: .quad 0x00000000fffffffe

    .text
    .p2align 6
.Lplace_start:
    .skip 16, 0xcc
    .globl p256_mul_mont
    .type p256_mul_mont, @function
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
    // u = T_hi + E, E = (T_lo + W·2⁶⁴ + Q·p3·2¹⁹²) >> 256 summed without waiting for T_hi:
    //   e4 = w3 + h0 + l1, e5 = w4 + h1 + l2, e6 = h2 + l3, e7 = h3 (+ carries; h_i:l_i = q_i·p3).
    // e7 ≤ hi(q3·p3) + 2 ≤ 2⁶⁴ − 2³² + 2, so E < 2²⁵⁶.
    mov r12d, 32
    mov rdx, [rip+.LC_P3]
    xor r14d, r14d
    shlx rax, r8, r12
    adcx r9, rax                // q1
    mulx r13, rdi, r8           // h0:l0
    adox r11, rdi
    shrx rax, r8, r12
    shlx rdi, r9, r12
    lea rax, [rax+rdi]          // w1
    adcx r10, rax               // q2
    mulx r8, rdi, r9            // h1:l1
    adox r13, rdi               // e4 = h0 + l1
    shrx rax, r9, r12
    shlx rdi, r10, r12
    lea rax, [rax+rdi]          // w2
    adcx r11, rax               // q3
    mulx r9, rdi, r10           // h2:l2
    adox r8, rdi                // e5 = h1 + l2
    shrx rax, r10, r12
    shlx rdi, r11, r12
    lea rax, [rax+rdi]          // w3
    adcx r13, rax               // e4 += w3
    mulx r10, rdi, r11          // h3:l3
    adox r9, rdi                // e6 = h2 + l3
    shrx rax, r11, r12          // w4
    adcx r8, rax                // e5 += w4
    adcx r9, r14
    adox r10, r14               // e7 = h3 (+ carries, cannot overflow)
    adcx r10, r14
    xor r11d, r11d
    adc  rbx, r13
    adc  rbp, r8
    adc  rsi, r9
    adc  rcx, r10
    adc  r11, r11
    // u = r11:rcx:rsi:rbp:rbx < 2p.

    mov rax, rbx
    add rax, 1
    mov r8, rbp
    adc r8, [rip+.LC_C1]
    mov r9, rsi
    adc r9, -1
    mov rdi, rcx
    adc rdi, [rip+.LC_C3]
    adc r11, -1
    cmovc rbx, rax
    cmovc rbp, r8
    cmovc rsi, r9
    cmovc rcx, rdi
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
    .skip 1024 - (. - .Lplace_start), 0xcc
    .section .note.GNU-stack,"",@progbits
