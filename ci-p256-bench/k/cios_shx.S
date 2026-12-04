// P-256 Montgomery multiplication: r = x·y·2⁻²⁵⁶ mod p, for x, y < p, result < p.
// p = 2²⁵⁶ − 2²²⁴ + 2¹⁹² + 2⁹⁶ − 1 = [−1, 2³²−1, 0, 0xffffffff00000001] (little-endian words).
//
// ABI (SysV x86-64), compatible with evmone's
//   intx::uint256 (*)(const uint256& x, const uint256& y, const uint256& m, uint64_t m_inv):
//   rdi = result pointer (hidden sret, returned in rax), rsi = x, rdx = y; rcx, r8 ignored.
//
// CIOS with MULX/ADCX/ADOX. Because p0 = −1, m_inv = 1 and q = t0. Words 0 and 1 of p sum to
// 2⁹⁶ − 1, so t0 + q·(2⁹⁶ − 1) = q·2⁹⁶: each reduction row adds q·2³² to words 1-2 and q·p3
// to words 3-4.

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
    // t0=r8 t1=r9 t2=r10 t3=rax t4=r11 t5=rdi, mulx lo=rbx hi=rbp, x=rsi, y=rcx.
    push rbx
    push rbp
    push rdi
    push r12
    mov r12d, 32
    mov rcx, rdx

    // Row 0: t = x·y0.
    xor edi, edi
    mov rdx, [rcx]
    mulx r9, r8, [rsi]
    mulx r10, rbx, [rsi+8]
    adcx r9, rbx
    mulx rax, rbx, [rsi+16]
    adcx r10, rbx
    mulx r11, rbx, [rsi+24]
    adcx rax, rbx
    adcx r11, rdi
    // Reduce 0: q = r8. Words: r9 r10 rax r11 rdi.
    mov rdx, r8
    xor r8d, r8d
    shlx rbx, rdx, r12
    shrx rbp, rdx, r12
    adcx r9, rbx
    adcx r10, rbp
    mulx rbp, rbx, [rip+.LC_P3]
    adcx rax, rbx
    adcx r11, rbp
    adcx rdi, r8

    // Row 1: a = r9 r10 rax r11 rdi, z = r8.
    mov rdx, [rcx+8]
    xor r8d, r8d
    mulx rbp, rbx, [rsi]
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
    // Reduce 1: q = r9. Words: r10 rax r11 rdi r8.
    mov rdx, r9
    xor r9d, r9d
    shlx rbx, rdx, r12
    shrx rbp, rdx, r12
    adcx r10, rbx
    adcx rax, rbp
    mulx rbp, rbx, [rip+.LC_P3]
    adcx r11, rbx
    adcx rdi, rbp
    adcx r8, r9

    // Row 2: a = r10 rax r11 rdi r8, z = r9.
    mov rdx, [rcx+16]
    xor r9d, r9d
    mulx rbp, rbx, [rsi]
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
    // Reduce 2: q = r10. Words: rax r11 rdi r8 r9.
    mov rdx, r10
    xor r10d, r10d
    shlx rbx, rdx, r12
    shrx rbp, rdx, r12
    adcx rax, rbx
    adcx r11, rbp
    mulx rbp, rbx, [rip+.LC_P3]
    adcx rdi, rbx
    adcx r8, rbp
    adcx r9, r10

    // Row 3: a = rax r11 rdi r8 r9, z = r10.
    mov rdx, [rcx+24]
    xor r10d, r10d
    mulx rbp, rbx, [rsi]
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
    // Reduce 3: q = rax. Words: r11 rdi r8 r9 r10 (< 2p).
    mov rdx, rax
    xor eax, eax
    shlx rbx, rdx, r12
    shrx rbp, rdx, r12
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
    pop r12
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
