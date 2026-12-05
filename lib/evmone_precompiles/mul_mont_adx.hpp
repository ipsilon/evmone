// evmone: Fast Ethereum Virtual Machine implementation
// Copyright 2026 The evmone Authors.
// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "modarith.hpp"

#ifdef __x86_64__
namespace evmone::crypto
{
/// Asm building blocks of the 4-word Montgomery multiplication with MULX, ADCX and ADOX,
/// independent of the modulus.
namespace adx
{
// NOLINTBEGIN(hicpp-no-assembler,misc-const-correctness)

/// The registers shared by all blocks: the multiplicand x, the scratch words and a spare
/// register that holds no value.
// The scratch words are in-out operands of every block, so GCC 16 keeps the accumulator in
// place between the blocks. With block-local scratch words it adds 9 instructions to the CIOS
// kernel and 2 to the SOS kernel.
struct Regs
{
    uint64_t x0, x1, x2, x3;
    uint64_t lo, hi;
    uint64_t spare;

    /// Loads x; the scratch words start without code.
    [[gnu::always_inline]] explicit Regs(const intx::uint256& x) noexcept
      : x0{x[0]}, x1{x[1]}, x2{x[2]}, x3{x[3]}, lo{0}, hi{0}, spare{0}
    {
        asm("" : "=r"(lo), "=r"(hi));
    }

    /// Starts the spare register without code, for the blocks that take it.
    // Started in Regs(), it makes GCC 16 add a store to the SOS kernel, which does not use it.
    [[gnu::always_inline]] void start_spare() noexcept { asm("" : "=r"(spare)); }
};

// clang-format off
/// Adds xi⋅rdx to the accumulator: the low half to dl on CF, the high half to dh on OF.
#define MULX_ADCX_ADOX(xi, dl, dh)          \
    "mulxq %[" #xi "], %[lo], %[hi]\n\t"    \
    "adcxq %[lo], %[" #dl "]\n\t"           \
    "adoxq %[hi], %[" #dh "]\n\t"
// clang-format on

/// Sets a0..a4 to x⋅y0 and z to 0.
[[gnu::always_inline]] inline void mul_row(uint64_t& a0, uint64_t& a1, uint64_t& a2, uint64_t& a3,
    uint64_t& a4, uint64_t& z, Regs& regs, const uint64_t& y0) noexcept
{
    // y0 is loaded after the xor. As an input in rdx it is loaded before the xor, which adds 2.5
    // to 5 cycles to the latency of dependent SOS multiplications on Zen 3.
    asm inline(
        "xorl %k[z], %k[z]\n\t"
        "movq %[y0], %%rdx\n\t"
        "mulxq %[x0], %[a0], %[a1]\n\t"
        "mulxq %[x1], %[lo], %[a2]\n\t"
        "adcxq %[lo], %[a1]\n\t"
        "mulxq %[x2], %[lo], %[a3]\n\t"
        "adcxq %[lo], %[a2]\n\t"
        "mulxq %[x3], %[lo], %[a4]\n\t"
        "adcxq %[lo], %[a3]\n\t"
        "adcxq %[z], %[a4]"
        : [a0] "=&r"(a0), [a1] "=&r"(a1), [a2] "=&r"(a2), [a3] "=&r"(a3), [a4] "=&r"(a4),
        [z] "=&r"(z), [lo] "+&r"(regs.lo)
        : [x0] "r"(regs.x0), [x1] "r"(regs.x1), [x2] "r"(regs.x2), [x3] "r"(regs.x3), [y0] "m"(y0)
        : "cc", "rdx");
}

/// Adds x⋅yi to a0..a4, the carry goes to a5.
[[gnu::always_inline]] inline void mul_add_row(uint64_t& a0, uint64_t& a1, uint64_t& a2,
    uint64_t& a3, uint64_t& a4, uint64_t& a5, Regs& regs, uint64_t yi) noexcept
{
    // The row uses 13 registers. With the spare register and the pointer to y, which stays
    // live, they are 15, all there are, so the compilers spill the result pointer instead of
    // keeping it in a register.
    asm inline("xorl %k[a5], %k[a5]\n\t"  //
        MULX_ADCX_ADOX(x0, a0, a1)        //
        MULX_ADCX_ADOX(x1, a1, a2)        //
        MULX_ADCX_ADOX(x2, a2, a3)        //
        "mulxq %[x3], %[lo], %[hi]\n\t"   //
        "adcxq %[lo], %[a3]\n\t"          //
        "adcxq %[a5], %[hi]\n\t"          //
        "adoxq %[hi], %[a4]\n\t"          //
        "adoxq %[a5], %[a5]"
        : [a0] "+&r"(a0), [a1] "+&r"(a1), [a2] "+&r"(a2), [a3] "+&r"(a3), [a4] "+r"(a4),
        [a5] "=&r"(a5), [lo] "+&r"(regs.lo), [hi] "+&r"(regs.hi), "+r"(regs.spare)
        : [x0] "r"(regs.x0), [x1] "r"(regs.x1), [x2] "r"(regs.x2), [x3] "r"(regs.x3), "d"(yi)
        : "cc");
}

// clang-format off
/// Adds x⋅rdx to a0..a3 and puts the carry in a4. Requires a4 = 0 and CF = OF = 0.
#define MUL_ADD_ROW_TOP(a0, a1, a2, a3, a4)  \
    MULX_ADCX_ADOX(x0, a0, a1)              \
    MULX_ADCX_ADOX(x1, a1, a2)              \
    MULX_ADCX_ADOX(x2, a2, a3)              \
    "mulxq %[x3], %[lo], %[hi]\n\t"         \
    "adcxq %[lo], %[" #a3 "]\n\t"           \
    "adcxq %[" #a4 "], %[hi]\n\t"           \
    "adoxq %[hi], %[" #a4 "]"
// clang-format on

/// Sets t0..t7 to the product x⋅y, as intx::umul().
[[gnu::always_inline]] inline void umul(uint64_t& t0, uint64_t& t1, uint64_t& t2, uint64_t& t3,
    uint64_t& t4, uint64_t& t5, uint64_t& t6, uint64_t& t7, Regs& regs,
    const intx::uint256& y) noexcept
{
    // The rows load the words of y themselves, so the compilers cannot load them early and hold
    // them in registers. The last row loads y[3] through the pointer to y and reuses its register
    // for t7. Rows 2 and 3 also take the finished low words, unchanged: all 15 registers are then
    // taken, so the compilers spill the result pointer, not a low word. As inputs instead of
    // in-out operands, they cost GCC 16 two more instructions.
    uint64_t z = 0;
    mul_row(t0, t1, t2, t3, t4, z, regs, y[0]);
    asm inline(
        "xorl %k[t5], %k[t5]\n\t"
        "movq %[y1], %%rdx\n\t"  //
        MUL_ADD_ROW_TOP(t1, t2, t3, t4, t5)
        : [t1] "+&r"(t1), [t2] "+&r"(t2), [t3] "+&r"(t3), [t4] "+&r"(t4), [t5] "=&r"(t5),
        [lo] "+&r"(regs.lo), [hi] "+&r"(regs.hi)
        : [x0] "r"(regs.x0), [x1] "r"(regs.x1), [x2] "r"(regs.x2), [x3] "r"(regs.x3), [y1] "m"(y[1])
        : "cc", "rdx");
    asm inline(
        "xorl %k[t6], %k[t6]\n\t"
        "movq %[y2], %%rdx\n\t"  //
        MUL_ADD_ROW_TOP(t2, t3, t4, t5, t6)
        : [t2] "+&r"(t2), [t3] "+&r"(t3), [t4] "+&r"(t4), [t5] "+&r"(t5), [t6] "=&r"(t6),
        [lo] "+&r"(regs.lo), [hi] "+&r"(regs.hi), "+r"(t0), "+r"(t1)
        : [x0] "r"(regs.x0), [x1] "r"(regs.x1), [x2] "r"(regs.x2), [x3] "r"(regs.x3), [y2] "m"(y[2])
        : "cc", "rdx");
    asm inline(
        "movq 24(%[t7]), %%rdx\n\t"
        "xorl %k[t7], %k[t7]\n\t"  //
        MUL_ADD_ROW_TOP(t3, t4, t5, t6, t7)
        : [t3] "+&r"(t3), [t4] "+&r"(t4), [t5] "+&r"(t5), [t6] "+&r"(t6), [t7] "=&r"(t7),
        [lo] "+&r"(regs.lo), [hi] "+&r"(regs.hi), "+r"(t0), "+r"(t1), "+r"(t2)
        : [x0] "r"(regs.x0), [x1] "r"(regs.x1), [x2] "r"(regs.x2), [x3] "r"(regs.x3), "[t7]"(&y[0])
        : "cc", "rdx", "memory");
}

/// Sets t0..t7 to the square x⋅x.
[[gnu::always_inline]] inline void usqr(uint64_t& t0, uint64_t& t1, uint64_t& t2, uint64_t& t3,
    uint64_t& t4, uint64_t& t5, uint64_t& t6, uint64_t& t7, Regs& regs,
    const intx::uint256& x) noexcept
{
    // The block loads x through the pointer in the register of t6, after the zero idiom: with x as
    // register inputs, Clang 23 copies the words through the stack first, and the loads before the
    // xor add 1.5 cycles on Zen 3.
    uint64_t x0 = 0;
    uint64_t x1 = 0;
    uint64_t x2 = 0;
    uint64_t x3 = 0;
    // The cross products xi⋅xj, i < j, are summed in t1..t6 in three rows (t7 stays 0, the carry
    // chains end with CF = OF = 0 because the partial sums fit). Then the ADCX chain doubles
    // t1..t6 into t1..t7 while the ADOX chain adds the squares xi⋅xi: 10 MULX instead of 16.
    // Two ADC chains, one after the other, would be 42 bytes shorter but a cycle slower.
    asm inline(
        "xorl %k[t7], %k[t7]\n\t"
        "movq (%[t6]), %[x0]\n\t"
        "movq 8(%[t6]), %[x1]\n\t"
        "movq 16(%[t6]), %[x2]\n\t"
        "movq 24(%[t6]), %[x3]\n\t"
        "movq %[x0], %%rdx\n\t"
        "mulxq %[x1], %[t1], %[t2]\n\t"
        "mulxq %[x2], %[lo], %[t3]\n\t"
        "adcxq %[lo], %[t2]\n\t"
        "mulxq %[x3], %[lo], %[t4]\n\t"
        "adcxq %[lo], %[t3]\n\t"
        "adcxq %[t7], %[t4]\n\t"
        "movq %[x1], %%rdx\n\t"
        "xorl %k[t5], %k[t5]\n\t"
        "mulxq %[x2], %[lo], %[hi]\n\t"
        "adcxq %[lo], %[t3]\n\t"
        "adoxq %[hi], %[t4]\n\t"
        "mulxq %[x3], %[lo], %[hi]\n\t"
        "adcxq %[lo], %[t4]\n\t"
        "adoxq %[hi], %[t5]\n\t"
        "adcxq %[t7], %[t5]\n\t"
        "movq %[x2], %%rdx\n\t"
        "mulxq %[x3], %[lo], %[t6]\n\t"
        "adcxq %[lo], %[t5]\n\t"
        "adcxq %[t7], %[t6]\n\t"
        "movq %[x0], %%rdx\n\t"
        "mulxq %%rdx, %[t0], %[hi]\n\t"
        "adcxq %[t1], %[t1]\n\t"
        "adoxq %[hi], %[t1]\n\t"
        "movq %[x1], %%rdx\n\t"
        "mulxq %%rdx, %[lo], %[hi]\n\t"
        "adcxq %[t2], %[t2]\n\t"
        "adoxq %[lo], %[t2]\n\t"
        "adcxq %[t3], %[t3]\n\t"
        "adoxq %[hi], %[t3]\n\t"
        "movq %[x2], %%rdx\n\t"
        "mulxq %%rdx, %[lo], %[hi]\n\t"
        "adcxq %[t4], %[t4]\n\t"
        "adoxq %[lo], %[t4]\n\t"
        "adcxq %[t5], %[t5]\n\t"
        "adoxq %[hi], %[t5]\n\t"
        "movq %[x3], %%rdx\n\t"
        "mulxq %%rdx, %[lo], %[hi]\n\t"
        "adcxq %[t6], %[t6]\n\t"
        "adoxq %[lo], %[t6]\n\t"
        "adcxq %[t7], %[t7]\n\t"
        "adoxq %[hi], %[t7]"
        : [t0] "=&r"(t0), [t1] "=&r"(t1), [t2] "=&r"(t2), [t3] "=&r"(t3), [t4] "=&r"(t4),
        [t5] "=&r"(t5), [t6] "=&r"(t6), [t7] "=&r"(t7), [lo] "+&r"(regs.lo), [hi] "+&r"(regs.hi),
        [x0] "=&r"(x0), [x1] "=&r"(x1), [x2] "=&r"(x2), [x3] "=&r"(x3)
        : "[t6]"(&x[0])
        : "cc", "rdx", "memory");
}

/// Adds b0..b3 to a0..a3, the carry goes to c as 0 or 2⁶⁴ − 1.
[[gnu::always_inline]] inline void add(uint64_t& a0, uint64_t& a1, uint64_t& a2, uint64_t& a3,
    uint64_t& c, uint64_t b0, uint64_t b1, uint64_t b2, uint64_t b3) noexcept
{
    asm inline(
        "addq %[b0], %[a0]\n\t"
        "adcq %[b1], %[a1]\n\t"
        "adcq %[b2], %[a2]\n\t"
        "adcq %[b3], %[a3]\n\t"
        "sbbq %[c], %[c]"
        : [a0] "+&r"(a0), [a1] "+&r"(a1), [a2] "+&r"(a2), [a3] "+r"(a3), [c] "=&r"(c)
        : [b0] "r"(b0), [b1] "r"(b1), [b2] "r"(b2), [b3] "r"(b3)
        : "cc");
}

#undef MUL_ADD_ROW_TOP
#undef MULX_ADCX_ADOX
// NOLINTEND(hicpp-no-assembler,misc-const-correctness)
}  // namespace adx

/// The P-256 field multiplication from the adx blocks and P-256 specific blocks.
namespace p256_blocks
{
// NOLINTBEGIN(hicpp-no-assembler,misc-const-correctness)
using adx::Regs;

/// 2³²: q⋅2⁹⁶ is added as the product q⋅2³² shifted by a word.
inline constexpr uint64_t K1 = uint64_t{1} << 32;
inline constexpr uint64_t P1 = P256_FIELD_PRIME[1];
inline constexpr uint64_t P3 = P256_FIELD_PRIME[3];

/// Adds q⋅p to a0..a5 for q = a0 with the CF chain only; a0 becomes 0.
/// For P-256, q⋅p = −q + q⋅2⁹⁶ + q⋅p3⋅2¹⁹² and −q cancels a0.
[[gnu::always_inline]] inline void reduce_adcx(uint64_t& a0, uint64_t& a1, uint64_t& a2,
    uint64_t& a3, uint64_t& a4, uint64_t& a5, Regs& regs) noexcept
{
    const uint64_t q = a0;
    asm inline(
        "xorl %k[a0], %k[a0]\n\t"
        "mulxq %[k1], %[lo], %[hi]\n\t"
        "adcxq %[lo], %[a1]\n\t"
        "adcxq %[hi], %[a2]\n\t"
        "mulxq %[p3], %[lo], %[hi]\n\t"
        "adcxq %[lo], %[a3]\n\t"
        "adcxq %[hi], %[a4]\n\t"
        "adcxq %[a0], %[a5]"
        : [a0] "=&r"(a0), [a1] "+&r"(a1), [a2] "+&r"(a2), [a3] "+r"(a3), [a4] "+r"(a4),
        [a5] "+r"(a5), [lo] "+&r"(regs.lo), [hi] "+&r"(regs.hi)
        : [k1] "m"(K1), [p3] "m"(P3), "d"(q)
        : "cc");
}

/// Adds q⋅p to a1..a5 as reduce_adcx(), with the ADD/ADC chain.
[[gnu::always_inline]] inline void reduce_add(uint64_t q, uint64_t& a1, uint64_t& a2, uint64_t& a3,
    uint64_t& a4, uint64_t& a5, Regs& regs) noexcept
{
    asm inline(
        "mulxq %[k1], %[lo], %[hi]\n\t"
        "addq %[lo], %[a1]\n\t"
        "adcq %[hi], %[a2]\n\t"
        "mulxq %[p3], %[lo], %[hi]\n\t"
        "adcq %[lo], %[a3]\n\t"
        "adcq %[hi], %[a4]\n\t"
        "adcq $0, %[a5]"
        : [a1] "+&r"(a1), [a2] "+&r"(a2), [a3] "+r"(a3), [a4] "+r"(a4), [a5] "+r"(a5),
        [lo] "+&r"(regs.lo), [hi] "+&r"(regs.hi)
        : [k1] "m"(K1), [p3] "m"(P3), "d"(q)
        : "cc");
}

/// Subtracts p from r0..r3 unless it borrows, also from the carry word c. Requires r < 2²⁵⁶ + p.
/// The result is less than p if r < 2p.
[[gnu::always_inline]] inline void sub_p(
    uint64_t& r0, uint64_t& r1, uint64_t& r2, uint64_t& r3, uint64_t c, Regs& regs) noexcept
{
    uint64_t d2 = 0;
    uint64_t d3 = 0;
    asm inline(
        "movq %[r0], %[d0]\n\t"
        "subq $-1, %[d0]\n\t"
        "movq %[r1], %[d1]\n\t"
        "sbbq %[p1], %[d1]\n\t"
        "movq %[r2], %[d2]\n\t"
        "sbbq $0, %[d2]\n\t"
        "movq %[r3], %[d3]\n\t"
        "sbbq %[p3], %[d3]\n\t"
        "sbbq $0, %[c]\n\t"
        "cmovncq %[d0], %[r0]\n\t"
        "cmovncq %[d1], %[r1]\n\t"
        "cmovncq %[d2], %[r2]\n\t"
        "cmovncq %[d3], %[r3]"
        : [r0] "+r"(r0), [r1] "+r"(r1), [r2] "+r"(r2), [r3] "+r"(r3), [c] "+r"(c),
        [d0] "+&r"(regs.lo), [d1] "+&r"(regs.hi), [d2] "=&r"(d2), [d3] "=&r"(d3)
        : [p1] "m"(P1), [p3] "m"(P3)
        : "cc");
}

/// Reduces the low half t0..t3 of the product T in one pass: sets e0..e3 (in e0, t0, t1, t2)
/// to E = ⌊(T_lo + Q⋅2⁹⁶ + Q⋅p3⋅2¹⁹²) / 2²⁵⁶⌋ for the quotient Q with T + Q⋅p ≡ 0 mod 2²⁵⁶.
/// Then (T + Q⋅p) / 2²⁵⁶ = T_hi + E. t3 is clobbered.
[[gnu::always_inline]] inline void reduce_sos(
    uint64_t& t0, uint64_t& t1, uint64_t& t2, uint64_t& t3, uint64_t& e0, Regs& regs) noexcept
{
    // T + Q⋅p = S − Q for S = T + Q⋅2⁹⁶ + Q⋅p3⋅2¹⁹² (p = p3⋅2¹⁹² + 2⁹⁶ − 1), and S ≡ Q mod 2²⁵⁶:
    // the low words of S are the quotient words. Word k of S depends only on q_j for j < k, so
    // q_k is read off as soon as word k is summed (CF chain), while the products q_k⋅p3 = h:l
    // are summed on the OF chain (l0 into word 3, the rest into E). Q⋅2⁹⁶ = W⋅2⁶⁴ for
    // w_k = (q_(k−1) >> 32) | (q_k << 32).
    uint64_t cnt = 0;
    uint64_t z = 0;
    uint64_t p3 = 0;
    asm inline(
        "movl $32, %k[cnt]\n\t"
        "movq %[p3m], %[p3]\n\t"
        "xorl %k[z], %k[z]\n\t"
        "shlxq %[cnt], %[t0], %[s0]\n\t"
        "adcxq %[s0], %[t1]\n\t"         // q1
        "mulxq %[t0], %[s1], %[e0]\n\t"  // h0:l0
        "adoxq %[s1], %[t3]\n\t"
        "shrxq %[cnt], %[t0], %[s0]\n\t"
        "shlxq %[cnt], %[t1], %[s1]\n\t"
        "leaq (%[s0],%[s1]), %[s0]\n\t"  // w1
        "adcxq %[s0], %[t2]\n\t"         // q2
        "mulxq %[t1], %[s1], %[t0]\n\t"  // h1:l1
        "adoxq %[s1], %[e0]\n\t"         // e0 = h0 + l1
        "shrxq %[cnt], %[t1], %[s0]\n\t"
        "shlxq %[cnt], %[t2], %[s1]\n\t"
        "leaq (%[s0],%[s1]), %[s0]\n\t"  // w2
        "adcxq %[s0], %[t3]\n\t"         // q3
        "mulxq %[t2], %[s1], %[t1]\n\t"  // h2:l2
        "adoxq %[s1], %[t0]\n\t"         // e1 = h1 + l2
        "shrxq %[cnt], %[t2], %[s0]\n\t"
        "shlxq %[cnt], %[t3], %[s1]\n\t"
        "leaq (%[s0],%[s1]), %[s0]\n\t"   // w3
        "adcxq %[s0], %[e0]\n\t"          // e0 += w3
        "mulxq %[t3], %[s1], %[t2]\n\t"   // h3:l3
        "adoxq %[s1], %[t1]\n\t"          // e2 = h2 + l3
        "shrxq %[cnt], %[t3], %[s0]\n\t"  // w4
        "adcxq %[s0], %[t0]\n\t"          // e1 += w4
        "adcxq %[z], %[t1]\n\t"
        "adoxq %[z], %[t2]\n\t"  // e3 = h3, cannot overflow
        "adcxq %[z], %[t2]"
        : [t0] "+&r"(t0), [t1] "+&r"(t1), [t2] "+&r"(t2), [t3] "+&r"(t3), [e0] "=&r"(e0),
        [s0] "+&r"(regs.lo), [s1] "+&r"(regs.hi), [cnt] "=&r"(cnt), [z] "=&r"(z), [p3] "=&d"(p3)
        : [p3m] "m"(P3)
        : "cc");
}

/// Reduces the value r0..r3 + 2²⁵⁶ below 2²⁵⁶ by subtracting p if the carry word c is 2⁶⁴ − 1,
/// otherwise keeps r0..r3. Requires the value below 2²⁵⁶ + p.
[[gnu::always_inline]] inline void sub_p_if_carry(
    uint64_t& r0, uint64_t& r1, uint64_t& r2, uint64_t& r3, uint64_t c, Regs& regs) noexcept
{
    // p⋅c for the mask c: the words c, c mod 2³², 0 and −(c mod 2³²).
    asm inline(
        "movl %k[c], %k[t]\n\t"
        "movq %[t], %[t3]\n\t"
        "negq %[t3]\n\t"
        "subq %[c], %[r0]\n\t"
        "sbbq %[t], %[r1]\n\t"
        "sbbq $0, %[r2]\n\t"
        "sbbq %[t3], %[r3]"
        : [r0] "+r"(r0), [r1] "+r"(r1), [r2] "+r"(r2), [r3] "+r"(r3), [t] "+&r"(regs.lo),
        [t3] "+&r"(regs.hi)
        : [c] "r"(c)
        : "cc");
}

// NOLINTEND(hicpp-no-assembler,misc-const-correctness)

/// Computes the Montgomery product x⋅y⋅2⁻²⁵⁶ mod p for any x, y below 2²⁵⁶: CIOS with ADCX
/// reductions except the last one. The result is below 2²⁵⁶, and less than p if x < p.
[[maybe_unused, gnu::always_inline]] inline intx::uint256 mul_cios(
    const intx::uint256& x, const intx::uint256& y) noexcept
{
    // CIOS (Koç, Acar, Kaliski, IEEE Micro 1996). The rows rotate the accumulator: the word
    // cleared by a reduction becomes the carry word of the next row.
    Regs regs{x};
    regs.start_spare();
    uint64_t t0 = 0;
    uint64_t t1 = 0;
    uint64_t t2 = 0;
    uint64_t t3 = 0;
    uint64_t t4 = 0;
    uint64_t t5 = 0;
    adx::mul_row(t0, t1, t2, t3, t4, t5, regs, y[0]);
    reduce_adcx(t0, t1, t2, t3, t4, t5, regs);
    adx::mul_add_row(t1, t2, t3, t4, t5, t0, regs, y[1]);
    reduce_adcx(t1, t2, t3, t4, t5, t0, regs);
    adx::mul_add_row(t2, t3, t4, t5, t0, t1, regs, y[2]);
    reduce_adcx(t2, t3, t4, t5, t0, t1, regs);
    adx::mul_add_row(t3, t4, t5, t0, t1, t2, regs, y[3]);
    reduce_add(t3, t4, t5, t0, t1, t2, regs);
    sub_p(t4, t5, t0, t1, t2, regs);
    return {t4, t5, t0, t1};
}

/// Computes the Montgomery product x⋅y⋅2⁻²⁵⁶ mod p for any x, y below 2²⁵⁶: SOS with one P-256
/// specific reduction pass. The result is below 2²⁵⁶.
[[maybe_unused, gnu::always_inline]] inline intx::uint256 mul_sos(
    const intx::uint256& x, const intx::uint256& y) noexcept
{
    // SOS (Koç, Acar, Kaliski, IEEE Micro 1996): the full product T = x⋅y first, then the
    // reduction of its low half. Departs from it in the reduction: one pass that uses the form
    // of p instead of a q⋅p product per word.
    Regs regs{x};
    uint64_t t0 = 0;
    uint64_t t1 = 0;
    uint64_t t2 = 0;
    uint64_t t3 = 0;
    uint64_t t4 = 0;
    uint64_t t5 = 0;
    uint64_t t6 = 0;
    uint64_t t7 = 0;
    adx::umul(t0, t1, t2, t3, t4, t5, t6, t7, regs, y);
    uint64_t e0 = 0;
    reduce_sos(t0, t1, t2, t3, e0, regs);
    uint64_t c = 0;
    adx::add(t4, t5, t6, t7, c, e0, t0, t1, t2);
    sub_p_if_carry(t4, t5, t6, t7, c, regs);
    return {t4, t5, t6, t7};
}

/// Computes the Montgomery square x⋅x⋅2⁻²⁵⁶ mod p as mul_sos(x, x), with the squaring product.
[[gnu::always_inline]] inline intx::uint256 sqr_sos(const intx::uint256& x) noexcept
{
    Regs regs{x};
    uint64_t t0 = 0;
    uint64_t t1 = 0;
    uint64_t t2 = 0;
    uint64_t t3 = 0;
    uint64_t t4 = 0;
    uint64_t t5 = 0;
    uint64_t t6 = 0;
    uint64_t t7 = 0;
    adx::usqr(t0, t1, t2, t3, t4, t5, t6, t7, regs, x);
    uint64_t e0 = 0;
    reduce_sos(t0, t1, t2, t3, e0, regs);
    uint64_t c = 0;
    adx::add(t4, t5, t6, t7, c, e0, t0, t1, t2);
    sub_p_if_carry(t4, t5, t6, t7, c, regs);
    return {t4, t5, t6, t7};
}
}  // namespace p256_blocks

/// Whether the P-256 kernel is built from the SOS blocks, else from the CIOS blocks.
// SOS takes 20 MULX instead of 24, but in p256verify the two are within 3%.
inline constexpr bool P256_SOS = true;

// Clang's instrumentation for ASan, for the stack depth in the sanitizer coverage and for the
// source-based coverage takes a register: the kernels inlined into functions with local variables
// are then one register short. The build defines EVMONE_COVERAGE for the source-based coverage.
#ifndef __clang__
#define EVMONE_INLINE_P256_KERNELS
#else
#if !__has_feature(address_sanitizer) && !__has_feature(coverage_sanitizer) && \
    !defined(EVMONE_COVERAGE)
#define EVMONE_INLINE_P256_KERNELS
#endif
#endif

/// The arithmetic modulo P256_FIELD_PRIME with the multiplication kernels inlined. Requires the
/// BMI2 and ADX instructions, except in the constant evaluation.
class ModArithP256Adx : public ModArith<intx::uint256>
{
public:
    constexpr explicit ModArithP256Adx(const intx::uint256& mod) noexcept : ModArith{mod}
    {
        assert(mod == P256_FIELD_PRIME);
    }

    /// Performs a modular multiplication of values in the internal form.
    [[gnu::always_inline]] constexpr intx::uint256 mul(
        const intx::uint256& x, const intx::uint256& y) const noexcept
    {
        if (std::is_constant_evaluated())
            return ModArith::mul(x, y);
        if constexpr (P256_SOS)
            return p256_blocks::mul_sos(x, y);
        else
            return p256_blocks::mul_cios(x, y);
    }

    /// Performs a modular squaring of a value in the internal form.
    [[gnu::always_inline]] constexpr intx::uint256 sqr(const intx::uint256& x) const noexcept
    {
        if (std::is_constant_evaluated())
            return ModArith::sqr(x);
        return p256_blocks::sqr_sos(x);
    }
};
}  // namespace evmone::crypto
#endif
