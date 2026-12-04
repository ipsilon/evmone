// P-256 Montgomery multiplication: r = x·y·2⁻²⁵⁶ mod p, for x, y < p, result < p.
// p = 2²⁵⁶ − 2²²⁴ + 2¹⁹² + 2⁹⁶ − 1 = [−1, 2³²−1, 0, 0xffffffff00000001] (little-endian words).
//
// ABI (SysV x86-64), compatible with evmone's
//   intx::uint256 (*)(const uint256& x, const uint256& y, const uint256& m, uint64_t m_inv):
//   rdi = result pointer (hidden sret, returned in rax), rsi = x, rdx = y; rcx, r8 ignored.
//
// CIOS with MULX/ADCX/ADOX, as kernel_ref.S (q = t0 because p0 = −1; each reduction adds q·2³²
// to words 1-2 and q·p3 to words 3-4), scheduled for Zen 3:
// - x is loaded into r12-r15 once instead of being a MULX memory operand 16 times. In the
//   latency bench, where x was just stored by the previous call, dispatch stalls on a full
//   MULX scheduler queue drop from 24.5 to 2.5 cycles per call, and the latency stops
//   depending on the caller's code layout.
// - Row 0 and reductions 0-2 add with ADCX, not ADD/ADC. Next to a MULX stream, Zen 3 runs
//   ADCX/ADOX (and shifts) at ~2/cycle, but each ADD/ADC/SUB/SBB/CMOV costs ~0.7 cycles of
//   MULX issue. ADC X, 0 becomes ADCX X, Z with Z zeroed by an XOR zero idiom.
// - Each row still starts with an XOR: it breaks the dependency of the row's CF chain on the
//   end of the preceding reduction's chain.
// - Reduction 3 keeps ADD/ADC: no product MULX is left in the call, and ADC measured 0.6 cycles
//   better in throughput. The final subtraction keeps SUB/SBB. Adding 2²⁵⁶ − p with ADCX instead
//   trades +0.5 cycles of latency for −1.3 cycles of throughput.
//
// Carry bounds (CIOS invariant: the value after each reduction is < 2p, so its top word is 0
// or 1):
// - Row 0: t = x·y0 < 2³²⁰. The last ADCX adds the carry to hi3 ≤ 2⁶⁴−2: no carry-out.
// - Reduction i: (t + q·p)/2⁶⁴ < 2p fits in 4 words + 1 bit, so the chain ends with CF = 0.
//   OF is 0 from the XOR.
// - Row i ≥ 1: a + x·y_i < 2p + p·2⁶⁴ < 2³²¹. The CF chain ends in hi3 + CF ≤ 2⁶⁴−1 (no
//   carry). The OF chain's carry out of word 4 becomes t5 through ADOX z, z (z = 0), which
//   leaves OF = 0. Both flags are 0 at the start of the next reduction.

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
    // t0-t5 rotate through r8 r9 r10 rax r11 rdi. MULX lo=rbx hi=rbp. x=r12-r15. y=rcx.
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
    // Row 0: t = x·y0 (CF chain only). rdi = t5 = 0.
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
    // Reduce 0: q = r8. The XOR zeroes q (the zero for the top carry) and clears CF, OF.
    mov rdx, r8
    xor r8d, r8d
    mulx rbp, rbx, [rip+.LC_2P32]
    adcx r9, rbx
    adcx r10, rbp
    mulx rbp, rbx, [rip+.LC_P3]
    adcx rax, rbx
    adcx r11, rbp
    adcx rdi, r8
    // Row 1: t += x·y1. lo words on the CF chain, hi words on the OF chain.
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
    // Reduce 1: q = r9. The XOR zeroes q (the zero for the top carry) and clears CF, OF.
    mov rdx, r9
    xor r9d, r9d
    mulx rbp, rbx, [rip+.LC_2P32]
    adcx r10, rbx
    adcx rax, rbp
    mulx rbp, rbx, [rip+.LC_P3]
    adcx r11, rbx
    adcx rdi, rbp
    adcx r8, r9
    // Row 2: t += x·y2. lo words on the CF chain, hi words on the OF chain.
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
    // Reduce 2: q = r10. The XOR zeroes q (the zero for the top carry) and clears CF, OF.
    mov rdx, r10
    xor r10d, r10d
    mulx rbp, rbx, [rip+.LC_2P32]
    adcx rax, rbx
    adcx r11, rbp
    mulx rbp, rbx, [rip+.LC_P3]
    adcx rdi, rbx
    adcx r8, rbp
    adcx r9, r10
    // Row 3: t += x·y3. lo words on the CF chain, hi words on the OF chain.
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
    // Reduce 3: q = rax.
    mov rdx, rax
    mulx rbp, rbx, [rip+.LC_2P32]
    add r11, rbx
    adc rdi, rbp
    mulx rbp, rbx, [rip+.LC_P3]
    adc r8, rbx
    adc r9, rbp
    adc r10, 0
    // Final subtraction: r − p if r ≥ p.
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
    pop r15
    pop r14
    pop r13
    pop r12
    pop rbp
    pop rbx
    ret
    .size p256_mul_mont, .-p256_mul_mont
    .section .note.GNU-stack,"",@progbits
