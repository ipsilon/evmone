// evmone: Fast Ethereum Virtual Machine implementation
// Copyright 2026 The evmone Authors.
// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <intx/intx.hpp>

#ifdef __x86_64__
// For the targets of mul_mont_256_p256_ptr: no endbr64 at the entry, and the calls through the
// pointer get the notrack prefix (CET indirect branch tracking). The attribute is part of the
// function type, so every declaration of a target needs it.
#if defined(__CET__) && (__CET__ & 1)
#define EVMONE_NOCF_CHECK [[gnu::nocf_check]]
#else
#define EVMONE_NOCF_CHECK
#endif

namespace evmone::crypto
{
/// The P-256 field prime 2²⁵⁶ - 2²²⁴ + 2¹⁹² + 2⁹⁶ - 1.
inline constexpr intx::uint256 P256_FIELD_PRIME{
    0xffffffffffffffff, 0x00000000ffffffff, 0, 0xffffffff00000001};

[[gnu::visibility("hidden")]] extern const bool cpu_has_adx;

EVMONE_NOCF_CHECK [[gnu::noinline]] intx::uint256 mul_mont_256_generic(const intx::uint256& x,
    const intx::uint256& y, const intx::uint256& m, uint64_t m_inv) noexcept;

[[gnu::visibility("hidden")]] extern decltype(&mul_mont_256_generic) mul_mont_256_p256_ptr;

namespace p256_adx
{
// The asm scratch outputs are not const: clang-tidy does not see asm outputs as modifications.
// NOLINTBEGIN(hicpp-no-assembler,misc-const-correctness)
// clang-format off

/// Adds src[off]⋅rdx to the accumulator: the low half to dl on CF, the high half to dh on OF.
#define MULX_ADD(off, src, dl, dh)                   \
    "mulxq " #off "(%[" #src "]), %[lo], %[hi]\n\t"  \
    "adcxq %[lo], %[" #dl "]\n\t"                    \
    "adoxq %[hi], %[" #dh "]\n\t"

/// Adds src[off]⋅rdx as MULX_ADD() and the pending CF carry to the high half before it is added.
/// The zero register z keeps zero.
#define MULX_ADD_LAST(off, src, dl, dh, z)           \
    "mulxq " #off "(%[" #src "]), %[lo], %[hi]\n\t"  \
    "adcxq %[lo], %[" #dl "]\n\t"                    \
    "adcxq %[" #z "], %[hi]\n\t"                     \
    "adoxq %[hi], %[" #dh "]\n\t"

/// Adds src[0..W-1]⋅rdx to the accumulator a0..aW, leaving the OF carry pending to the next word.
/// The zero register z keeps zero and CF = OF = 0 on entry.
#define MULX_ADD_ROW1(src, z) MULX_ADD_LAST(0, src, a0, a1, z)
#define MULX_ADD_ROW2(src, z) MULX_ADD(0, src, a0, a1) MULX_ADD_LAST(8, src, a1, a2, z)
#define MULX_ADD_ROW3(src, z) \
    MULX_ADD(0, src, a0, a1) MULX_ADD(8, src, a1, a2) MULX_ADD_LAST(16, src, a2, a3, z)
#define MULX_ADD_ROW4(src, z)                                                    \
    MULX_ADD(0, src, a0, a1) MULX_ADD(8, src, a1, a2) MULX_ADD(16, src, a2, a3) \
        MULX_ADD_LAST(24, src, a3, a4, z)

// clang-format on

/// The words of a W-word operand, for asm memory operands.
template <size_t W = 4>
using Words = uint64_t[W];

template <size_t W = 4>
[[gnu::always_inline]] inline const Words<W>& words(const uint64_t* p) noexcept
{
    return *reinterpret_cast<const Words<W>*>(p);
}

/// Sets the accumulator a0..a4 to x[]⋅y0.
[[gnu::always_inline]] inline void first_row(uint64_t& a0, uint64_t& a1, uint64_t& a2, uint64_t& a3,
    uint64_t& a4, const Words<>& x, uint64_t y0) noexcept
{
    uint64_t lo = 0;
    asm("mulxq (%[x]), %[a0], %[a1]\n\t"
        "mulxq 8(%[x]), %[lo], %[a2]\n\t"
        "addq %[lo], %[a1]\n\t"
        "mulxq 16(%[x]), %[lo], %[a3]\n\t"
        "adcq %[lo], %[a2]\n\t"
        "mulxq 24(%[x]), %[lo], %[a4]\n\t"
        "adcq %[lo], %[a3]\n\t"
        "adcq $0, %[a4]"
        : [a0] "=&r"(a0), [a1] "=&r"(a1), [a2] "=&r"(a2), [a3] "=&r"(a3), [a4] "=&r"(a4),
        [lo] "=&r"(lo)
        : [x] "r"(&x), "d"(y0), "m"(x)
        : "cc");
}

/// Adds x[]⋅yi to the accumulator a0..a4, the carry word goes to a5.
[[gnu::always_inline]] inline void product_row(uint64_t& a0, uint64_t& a1, uint64_t& a2,
    uint64_t& a3, uint64_t& a4, uint64_t& a5, const Words<>& x, uint64_t yi) noexcept
{
    uint64_t lo = 0;
    uint64_t hi = 0;
    asm("xorl %k[a5], %k[a5]\n\t" MULX_ADD_ROW4(x, a5) "adoxq %[a5], %[a5]"
        : [a0] "+r"(a0), [a1] "+r"(a1), [a2] "+r"(a2), [a3] "+r"(a3), [a4] "+r"(a4), [a5] "=&r"(a5),
        [lo] "=&r"(lo), [hi] "=&r"(hi)
        : [x] "r"(&x), "d"(yi), "m"(x)
        : "cc");
}

/// Adds q⋅m[] to the accumulator a0..a5, a0 becomes 0.
[[gnu::always_inline]] inline void reduce_row(uint64_t& a0, uint64_t& a1, uint64_t& a2,
    uint64_t& a3, uint64_t& a4, uint64_t& a5, const Words<>& m, uint64_t q) noexcept
{
    uint64_t lo = 0;
    uint64_t hi = 0;
    asm("xorl %k[lo], %k[lo]\n\t" MULX_ADD_ROW4(m, a0) "adoxq %[a0], %[a5]"
        : [a0] "+&r"(a0), [a1] "+r"(a1), [a2] "+r"(a2), [a3] "+r"(a3), [a4] "+r"(a4), [a5] "+r"(a5),
        [lo] "=&r"(lo), [hi] "=&r"(hi)
        : [m] "r"(&m), "d"(q), "m"(m)
        : "cc");
}

/// Adds q⋅m[] to the accumulator a0..a5 for the P-256 field prime m and q = a0.
/// Then q⋅m = -q + q⋅2⁹⁶ + q⋅m[3]⋅2¹⁹² and -q cancels a0, so a0 is not updated.
[[gnu::always_inline]] inline void reduce_row_p256(
    uint64_t& a1, uint64_t& a2, uint64_t& a3, uint64_t& a4, uint64_t& a5, uint64_t q) noexcept
{
    static constexpr uint64_t K1 = uint64_t{1} << 32;
    static constexpr uint64_t K3 = P256_FIELD_PRIME[3];
    uint64_t lo = 0;
    uint64_t hi = 0;
    // MULX does not change the flags: the second product is computed in the carry chain.
    asm("mulxq %[k1], %[lo], %[hi]\n\t"
        "addq %[lo], %[a1]\n\t"
        "adcq %[hi], %[a2]\n\t"
        "mulxq %[k3], %[lo], %[hi]\n\t"
        "adcq %[lo], %[a3]\n\t"
        "adcq %[hi], %[a4]\n\t"
        "adcq $0, %[a5]"
        : [a1] "+r"(a1), [a2] "+r"(a2), [a3] "+r"(a3), [a4] "+r"(a4), [a5] "+r"(a5), [lo] "=&r"(lo),
        [hi] "=&r"(hi)
        : [k1] "m"(K1), [k3] "m"(K3), "d"(q)
        : "cc");
}

/// Subtracts m from r0..r3 unless it borrows (also from the carry word c if present).
/// The borrow means r is below m.
#define SUB_UNLESS_BORROW(carry_word_sub)     \
    "movq %[r0], %[d0]\n\t"                   \
    "subq (%[m]), %[d0]\n\t"                  \
    "movq %[r1], %[d1]\n\t"                   \
    "sbbq 8(%[m]), %[d1]\n\t"                 \
    "movq %[r2], %[d2]\n\t"                   \
    "sbbq 16(%[m]), %[d2]\n\t"                \
    "movq %[r3], %[d3]\n\t"                   \
    "sbbq 24(%[m]), %[d3]\n\t" carry_word_sub \
    "cmovncq %[d0], %[r0]\n\t"                \
    "cmovncq %[d1], %[r1]\n\t"                \
    "cmovncq %[d2], %[r2]\n\t"                \
    "cmovncq %[d3], %[r3]"

/// Reduces r0..r3 with the carry word c to below m. Requires r < 2m.
[[gnu::always_inline]] inline void final_sub(
    uint64_t& r0, uint64_t& r1, uint64_t& r2, uint64_t& r3, uint64_t c, const Words<>& m) noexcept
{
    uint64_t d0 = 0;
    uint64_t d1 = 0;
    uint64_t d2 = 0;
    uint64_t d3 = 0;
    asm(SUB_UNLESS_BORROW("sbbq $0, %[c]\n\t")
        : [r0] "+r"(r0), [r1] "+r"(r1), [r2] "+r"(r2), [r3] "+r"(r3), [c] "+r"(c), [d0] "=&r"(d0),
        [d1] "=&r"(d1), [d2] "=&r"(d2), [d3] "=&r"(d3)
        : [m] "r"(&m), "m"(m)
        : "cc");
}

// NOLINTEND(hicpp-no-assembler,misc-const-correctness)
#undef SUB_UNLESS_BORROW
/// The CIOS rows: returns the result below 2m (or below R + m) in r0..r3 and the carry word c.
/// The reduce(a0, a1, a2, a3, a4, a5) adds q⋅m[] for q = a0⋅m_inv to the accumulator.
template <typename ReduceFn>
[[gnu::always_inline]] inline void mont_rows(uint64_t& r0, uint64_t& r1, uint64_t& r2, uint64_t& r3,
    uint64_t& c, const Words<>& x, const uint64_t* y, ReduceFn reduce) noexcept
{
    // The rows rotate the accumulator: the word dropped by a reduction becomes the next carry word.
    uint64_t t0 = 0;
    uint64_t t1 = 0;
    uint64_t t2 = 0;
    uint64_t t3 = 0;
    uint64_t t4 = 0;
    uint64_t t5 = 0;
    first_row(t0, t1, t2, t3, t4, x, y[0]);
    reduce(t0, t1, t2, t3, t4, t5);
    product_row(t1, t2, t3, t4, t5, t0, x, y[1]);
    reduce(t1, t2, t3, t4, t5, t0);
    product_row(t2, t3, t4, t5, t0, t1, x, y[2]);
    reduce(t2, t3, t4, t5, t0, t1);
    product_row(t3, t4, t5, t0, t1, t2, x, y[3]);
    reduce(t3, t4, t5, t0, t1, t2);
    r0 = t4;
    r1 = t5;
    r2 = t0;
    r3 = t1;
    c = t2;
}


[[gnu::always_inline]] inline intx::uint256 mul(
    const intx::uint256& x, const intx::uint256& y) noexcept
{
    uint64_t r0 = 0;
    uint64_t r1 = 0;
    uint64_t r2 = 0;
    uint64_t r3 = 0;
    uint64_t cw = 0;
    mont_rows(r0, r1, r2, r3, cw, words(&x[0]), &y[0],
        [](uint64_t& a0, uint64_t& a1, uint64_t& a2, uint64_t& a3, uint64_t& a4,
            uint64_t& a5) noexcept { reduce_row_p256(a1, a2, a3, a4, a5, a0); });
    final_sub(r0, r1, r2, r3, cw, words(&P256_FIELD_PRIME[0]));
    return {r0, r1, r2, r3};
}
}  // namespace p256_adx

/// Asm building blocks of the 4-word Montgomery multiplication with MULX, ADCX and ADOX,
/// independent of the modulus.
namespace adx
{
// NOLINTBEGIN(hicpp-no-assembler,misc-const-correctness)

/// The registers shared by all blocks: the multiplicand x, the scratch words and a spare
/// register that holds no value.
// The scratch words are in-out operands of every block, so GCC 16 keeps the accumulator in
// place between the blocks. With block-local scratch words it adds 8 moves.
struct Regs
{
    uint64_t x0, x1, x2, x3;
    uint64_t lo, hi;
    uint64_t spare;

    /// Loads x; the scratch words and the spare register start without code.
    [[gnu::always_inline]] explicit Regs(const intx::uint256& x) noexcept
      : x0{x[0]}, x1{x[1]}, x2{x[2]}, x3{x[3]}, lo{0}, hi{0}, spare{0}
    {
        asm("" : "=r"(lo), "=r"(hi), "=r"(spare));
    }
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
    // to 5 cycles to the latency of dependent S-xe-aa multiplications on Zen 3.
    asm("xorl %k[z], %k[z]\n\t"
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
    // live, they are 15, all there are, so the compilers spill the result pointer, as
    // C-gx-RRRr-m does, instead of keeping it in a register.
    asm("xorl %k[a5], %k[a5]\n\t"        //
        MULX_ADCX_ADOX(x0, a0, a1)       //
        MULX_ADCX_ADOX(x1, a1, a2)       //
        MULX_ADCX_ADOX(x2, a2, a3)       //
        "mulxq %[x3], %[lo], %[hi]\n\t"  //
        "adcxq %[lo], %[a3]\n\t"         //
        "adcxq %[a5], %[hi]\n\t"         //
        "adoxq %[hi], %[a4]\n\t"         //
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
    // in-out operands, GCC 16 moves t0 twice.
    uint64_t z = 0;
    mul_row(t0, t1, t2, t3, t4, z, regs, y[0]);
    asm("xorl %k[t5], %k[t5]\n\t"
        "movq %[y1], %%rdx\n\t"  //
        MUL_ADD_ROW_TOP(t1, t2, t3, t4, t5)
        : [t1] "+&r"(t1), [t2] "+&r"(t2), [t3] "+&r"(t3), [t4] "+&r"(t4), [t5] "=&r"(t5),
        [lo] "+&r"(regs.lo), [hi] "+&r"(regs.hi)
        : [x0] "r"(regs.x0), [x1] "r"(regs.x1), [x2] "r"(regs.x2), [x3] "r"(regs.x3), [y1] "m"(y[1])
        : "cc", "rdx");
    asm("xorl %k[t6], %k[t6]\n\t"
        "movq %[y2], %%rdx\n\t"  //
        MUL_ADD_ROW_TOP(t2, t3, t4, t5, t6)
        : [t2] "+&r"(t2), [t3] "+&r"(t3), [t4] "+&r"(t4), [t5] "+&r"(t5), [t6] "=&r"(t6),
        [lo] "+&r"(regs.lo), [hi] "+&r"(regs.hi), "+r"(t0), "+r"(t1)
        : [x0] "r"(regs.x0), [x1] "r"(regs.x1), [x2] "r"(regs.x2), [x3] "r"(regs.x3), [y2] "m"(y[2])
        : "cc", "rdx");
    asm("movq 24(%[t7]), %%rdx\n\t"
        "xorl %k[t7], %k[t7]\n\t"  //
        MUL_ADD_ROW_TOP(t3, t4, t5, t6, t7)
        : [t3] "+&r"(t3), [t4] "+&r"(t4), [t5] "+&r"(t5), [t6] "+&r"(t6), [t7] "=&r"(t7),
        [lo] "+&r"(regs.lo), [hi] "+&r"(regs.hi), "+r"(t0), "+r"(t1), "+r"(t2)
        : [x0] "r"(regs.x0), [x1] "r"(regs.x1), [x2] "r"(regs.x2), [x3] "r"(regs.x3), "[t7]"(&y[0])
        : "cc", "rdx", "memory");
}

/// Adds b0..b3 to a0..a3, the carry goes to c.
[[gnu::always_inline]] inline void add(uint64_t& a0, uint64_t& a1, uint64_t& a2, uint64_t& a3,
    uint64_t& c, uint64_t b0, uint64_t b1, uint64_t b2, uint64_t b3) noexcept
{
    asm("xorl %k[c], %k[c]\n\t"
        "adcq %[b0], %[a0]\n\t"
        "adcq %[b1], %[a1]\n\t"
        "adcq %[b2], %[a2]\n\t"
        "adcq %[b3], %[a3]\n\t"
        "adcq %[c], %[c]"
        : [a0] "+&r"(a0), [a1] "+&r"(a1), [a2] "+&r"(a2), [a3] "+r"(a3), [c] "=&r"(c)
        : [b0] "r"(b0), [b1] "r"(b1), [b2] "r"(b2), [b3] "r"(b3)
        : "cc");
}

#undef MUL_ADD_ROW_TOP
#undef MULX_ADCX_ADOX
// NOLINTEND(hicpp-no-assembler,misc-const-correctness)
}  // namespace adx

/// The P-256 field multiplication from the adx blocks and P-256 specific blocks, reproducing
/// the reference kernels of the genetic search.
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
    asm("xorl %k[a0], %k[a0]\n\t"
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
    asm("mulxq %[k1], %[lo], %[hi]\n\t"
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

/// Subtracts p from r0..r3 unless it borrows, also from the carry word c. Requires r < 2p.
[[gnu::always_inline]] inline void sub_p(
    uint64_t& r0, uint64_t& r1, uint64_t& r2, uint64_t& r3, uint64_t c, Regs& regs) noexcept
{
    uint64_t d2 = 0;
    uint64_t d3 = 0;
    asm("movq %[r0], %[d0]\n\t"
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

/// The words 1 and 3 of 2²⁵⁶ − p; the words 0 and 2 are 1 and −1.
inline constexpr uint64_t C1 = 0xffffffff00000000;
inline constexpr uint64_t C3 = 0x00000000fffffffe;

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
    asm("movl $32, %k[cnt]\n\t"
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

/// Subtracts p from r0..r3 if r ≥ p, by adding 2²⁵⁶ − p with the carry word c: the carry out
/// means r ≥ p. Requires r < 2p.
[[gnu::always_inline]] inline void sub_p_by_add(
    uint64_t& r0, uint64_t& r1, uint64_t& r2, uint64_t& r3, uint64_t c, Regs& regs) noexcept
{
    uint64_t d2 = 0;
    uint64_t d3 = 0;
    asm("movq %[r0], %[d0]\n\t"
        "addq $1, %[d0]\n\t"
        "movq %[r1], %[d1]\n\t"
        "adcq %[c1], %[d1]\n\t"
        "movq %[r2], %[d2]\n\t"
        "adcq $-1, %[d2]\n\t"
        "movq %[r3], %[d3]\n\t"
        "adcq %[c3], %[d3]\n\t"
        "adcq $-1, %[c]\n\t"
        "cmovcq %[d0], %[r0]\n\t"
        "cmovcq %[d1], %[r1]\n\t"
        "cmovcq %[d2], %[r2]\n\t"
        "cmovcq %[d3], %[r3]"
        : [r0] "+r"(r0), [r1] "+r"(r1), [r2] "+r"(r2), [r3] "+r"(r3), [c] "+r"(c),
        [d0] "+&r"(regs.lo), [d1] "+&r"(regs.hi), [d2] "=&r"(d2), [d3] "=&r"(d3)
        : [c1] "m"(C1), [c3] "m"(C3)
        : "cc");
}

// NOLINTEND(hicpp-no-assembler,misc-const-correctness)

/// The reference kernel C-gx-RRRr-m: CIOS with ADCX reductions except the last one.
[[gnu::always_inline]] inline intx::uint256 mul_cios(
    const intx::uint256& x, const intx::uint256& y) noexcept
{
    // CIOS (Koç, Acar, Kaliski, IEEE Micro 1996). The rows rotate the accumulator: the word
    // cleared by a reduction becomes the carry word of the next row.
    Regs regs{x};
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

/// The reference kernel S-xe-aa: SOS with one P-256 specific reduction pass.
[[gnu::always_inline]] inline intx::uint256 mul_sos(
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
    sub_p_by_add(t4, t5, t6, t7, c, regs);
    return {t4, t5, t6, t7};
}
}  // namespace p256_blocks
}  // namespace evmone::crypto
#endif
