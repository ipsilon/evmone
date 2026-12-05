// P-256 Montgomery multiplication: r = x·y·2⁻²⁵⁶ mod p, for x, y < p, result < p.
// p = 2²⁵⁶ − 2²²⁴ + 2¹⁹² + 2⁹⁶ − 1 = [−1, 2³²−1, 0, p3 = 0xffffffff00000001].
//
// ABI as kernel_ref.S: rdi = result (returned in rax), rsi = x, rdx = y; rcx, r8 ignored.
//
// Base: sched/gen/g_xreg_xxxa.S (x in r12-r15, ADCX/ADOX rows, ADCX reduction chains).
// Change: reductions 1-3 compute q·2³² without MULX and reductions 1-2 also q·p3 without it.
//
// Every reduction adds R = q·(p + 1)/2⁶⁴ = q·2³² + q·p3·2¹²⁸ = [lo, hi, w2, w3] to the words
// above q (q = t0, m_inv = 1), where
//   q·2³² = hi·2⁶⁴ + lo,  lo = q << 32,  hi = q >> 32,
//   q·p3  = q·2⁶⁴ − q·2³² + q = (q − hi − b)·2⁶⁴ + (q − lo mod 2⁶⁴),  b = [q < lo],
// so w2 = q − lo (SUB, borrow b) and w3 = q − hi − b (SBB). Because 0 ≤ q·p3 < 2¹²⁸, the SBB
// never borrows (q ≥ hi, and q = hi only for q = 0, where lo = b = 0). The four words equal the
// two MULX products of the reference (q·2³² and q·p3), so every later carry and the < 2p bound
// before the final subtraction are those of the reference.
//
//   reduction 0: MULX by 2³² and p3 (as the base)             2 MULX
//   reduction 1: MOV+SHL/SHR, SUB/SBB, ADD/ADC chain          0 MULX
//   reduction 2: SHLX/SHRX (32 in esi), SUB/SBB, ADD/ADC      0 MULX
//   reduction 3: SHLX/SHRX for q·2³², MULX by p3, ADCX chain  1 MULX
// 19 MULX instead of 24. The mix per reduction was chosen by measuring all 625 mixes of 5
// reduction forms on Zen 3 (reduction/sweep_full.txt): the timing is set by scheduling (MULX
// port, ALU queue assignment) more than by the dataflow. A shift-based reduction 0 is always
// slower, and shifts in all four reductions (16 MULX) cost ~5 cycles of latency.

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
    mov esi, 32             // SHLX/SHRX count; x is in r12-r15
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
    // Reduce 0: q = r8. Words: r9 r10 rax r11 rdi.
    mov rdx, r8
    xor r8d, r8d
    mulx rbp, rbx, [rip+.LC_2P32]
    adcx r9, rbx
    adcx r10, rbp
    mulx rbp, rbx, [rip+.LC_P3]
    adcx rax, rbx
    adcx r11, rbp
    adcx rdi, r8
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
    // Reduce 1: q = r9. Words: r10 rax r11 rdi r8. lo = rbx, hi = rbp, w2 = rdx, w3 = r9.
    mov rbp, r9
    shr rbp, 32
    mov rbx, r9
    shl rbx, 32
    mov rdx, r9
    sub rdx, rbx
    sbb r9, rbp             // no borrow: CF = 0
    add r10, rbx
    adc rax, rbp
    adc r11, rdx
    adc rdi, r9
    adc r8, 0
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
    // Reduce 2: q = r10. Words: rax r11 rdi r8 r9. lo = rbx, hi = rbp, w2 = rdx, w3 = r10.
    shlx rbx, r10, rsi
    shrx rbp, r10, rsi
    mov rdx, r10
    sub rdx, rbx
    sbb r10, rbp            // no borrow: CF = 0
    add rax, rbx
    adc r11, rbp
    adc rdi, rdx
    adc r8, r10
    adc r9, 0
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
    // Reduce 3: q = rax. Words: r11 rdi r8 r9 r10 (< 2p). q·2³² by shifts, q·p3 by MULX.
    shlx rbx, rax, rsi
    shrx rbp, rax, rsi
    mov rdx, rax
    xor eax, eax
    adcx r11, rbx
    adcx rdi, rbp
    mulx rbp, rbx, [rip+.LC_P3]
    adcx r8, rbx
    adcx r9, rbp
    adcx r10, rax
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
