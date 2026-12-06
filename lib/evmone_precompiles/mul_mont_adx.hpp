// evmone: Fast Ethereum Virtual Machine implementation
// Copyright 2026 The evmone Authors.
// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "modarith.hpp"

#ifdef __x86_64__
namespace evmone::crypto
{
// The Montgomery multiplication for 4-word operands using MULX (BMI2) and ADCX/ADOX (ADX).
//
// Coarsely Integrated Operand Scanning (CIOS): each word y[i] adds the product row x[]⋅y[i]
// to the accumulator, then the reduction row q⋅m[] with q = t[0]⋅m_inv zeroes the lowest word,
// which is dropped. Each row is a single asm statement running two carry chains: the low halves
// of the products are added on CF (ADCX), the high halves on OF (ADOX). The compiler allocates
// the accumulator words (the rotation costs no moves) and computes q, loads and stores. The final
// conditional subtraction is also asm: compilers turn the borrow into a register before the select.
//
// The accumulator stays below 2m (below R + m for the almost Montgomery multiplication with inputs
// below R), so it takes 5 words with the top word at most 1, and with the product added 6 words.
// For m < 2²⁵⁵ (sparse) the accumulator is below 2²⁵⁶ and, with the product added, below 2³²⁰:
// one word less.
//
// The high half of a 64-bit product is at most 2⁶⁴ - 2, so the last row's high half absorbs
// the pending CF carry before it is added on OF.

/// The rows of the 4-word Montgomery multiplication with MULX, ADCX and ADOX, which read x and m
/// from memory, and the multiplications from them.
namespace adx_rows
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
    asm inline(
        "mulxq (%[x]), %[a0], %[a1]\n\t"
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
    asm inline("xorl %k[a5], %k[a5]\n\t" MULX_ADD_ROW4(x, a5) "adoxq %[a5], %[a5]"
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
    asm inline("xorl %k[lo], %k[lo]\n\t" MULX_ADD_ROW4(m, a0) "adoxq %[a0], %[a5]"
        : [a0] "+&r"(a0), [a1] "+r"(a1), [a2] "+r"(a2), [a3] "+r"(a3), [a4] "+r"(a4), [a5] "+r"(a5),
        [lo] "=&r"(lo), [hi] "=&r"(hi)
        : [m] "r"(&m), "d"(q), "m"(m)
        : "cc");
}

/// Adds x[]⋅yi to the sparse accumulator a0..a3, the top word goes to a4.
[[gnu::always_inline]] inline void product_row_sparse(uint64_t& a0, uint64_t& a1, uint64_t& a2,
    uint64_t& a3, uint64_t& a4, const Words<>& x, uint64_t yi) noexcept
{
    uint64_t lo = 0;
    uint64_t hi = 0;
    asm inline("xorl %k[a4], %k[a4]\n\t" MULX_ADD_ROW4(x, a4)
        : [a0] "+r"(a0), [a1] "+r"(a1), [a2] "+r"(a2), [a3] "+r"(a3), [a4] "=&r"(a4),
        [lo] "=&r"(lo), [hi] "=&r"(hi)
        : [x] "r"(&x), "d"(yi), "m"(x)
        : "cc");
}

/// Adds q⋅m[] to the sparse accumulator a0..a4, a0 becomes 0.
[[gnu::always_inline]] inline void reduce_row_sparse(uint64_t& a0, uint64_t& a1, uint64_t& a2,
    uint64_t& a3, uint64_t& a4, const Words<>& m, uint64_t q) noexcept
{
    uint64_t lo = 0;
    uint64_t hi = 0;
    asm inline("xorl %k[lo], %k[lo]\n\t" MULX_ADD_ROW4(m, a0)
        : [a0] "+&r"(a0), [a1] "+r"(a1), [a2] "+r"(a2), [a3] "+r"(a3), [a4] "+r"(a4),
        [lo] "=&r"(lo), [hi] "=&r"(hi)
        : [m] "r"(&m), "d"(q), "m"(m)
        : "cc");
}

/// Adds q⋅m[] to the accumulator a0..a5 for the pseudo-Mersenne m = 2²⁵⁶ - c, c < 2⁶⁴.
/// Then q⋅m = q⋅2²⁵⁶ - q⋅c and the low word of q⋅c is a0, so a0 is not updated.
[[gnu::always_inline]] inline void reduce_row_pm(uint64_t& a1, uint64_t& a2, uint64_t& a3,
    uint64_t& a4, uint64_t& a5, uint64_t c, uint64_t q) noexcept
{
    uint64_t h = 0;
    asm inline(
        "mulxq %[c], %[h], %[h]\n\t"  // The high word of q⋅c.
        "addq %%rdx, %[a4]\n\t"
        "adcq $0, %[a5]\n\t"
        "subq %[h], %[a1]\n\t"
        "sbbq $0, %[a2]\n\t"
        "sbbq $0, %[a3]\n\t"
        "sbbq $0, %[a4]\n\t"
        "sbbq $0, %[a5]"
        : [a1] "+r"(a1), [a2] "+r"(a2), [a3] "+r"(a3), [a4] "+r"(a4), [a5] "+r"(a5), [h] "=&r"(h)
        : [c] "r"(c), "d"(q)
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
    asm inline(SUB_UNLESS_BORROW("sbbq $0, %[c]\n\t")
        : [r0] "+r"(r0), [r1] "+r"(r1), [r2] "+r"(r2), [r3] "+r"(r3), [c] "+r"(c), [d0] "=&r"(d0),
        [d1] "=&r"(d1), [d2] "=&r"(d2), [d3] "=&r"(d3)
        : [m] "r"(&m), "m"(m)
        : "cc");
}

/// Reduces r0..r3 to below m. Requires r < 2m.
[[gnu::always_inline]] inline void final_sub(
    uint64_t& r0, uint64_t& r1, uint64_t& r2, uint64_t& r3, const Words<>& m) noexcept
{
    uint64_t d0 = 0;
    uint64_t d1 = 0;
    uint64_t d2 = 0;
    uint64_t d3 = 0;
    asm inline(SUB_UNLESS_BORROW("")
        : [r0] "+r"(r0), [r1] "+r"(r1), [r2] "+r"(r2), [r3] "+r"(r3), [d0] "=&r"(d0),
        [d1] "=&r"(d1), [d2] "=&r"(d2), [d3] "=&r"(d3)
        : [m] "r"(&m), "m"(m)
        : "cc");
}

/// Computes x + y reduced to below m. Requires x + y < 2m < 2²⁵⁶.
[[gnu::always_inline]] inline intx::uint256 add(
    const intx::uint256& x, const intx::uint256& y, const Words<>& m) noexcept
{
    // The addition is also asm: GCC computes the top word of x + x with SETB and LEA.
    auto r0 = x[0];
    auto r1 = x[1];
    auto r2 = x[2];
    auto r3 = x[3];
    uint64_t d0 = 0;
    uint64_t d1 = 0;
    uint64_t d2 = 0;
    uint64_t d3 = 0;
    asm inline(
        "addq %[y0], %[r0]\n\t"
        "adcq %[y1], %[r1]\n\t"
        "adcq %[y2], %[r2]\n\t"
        "adcq %[y3], %[r3]\n\t" SUB_UNLESS_BORROW("")
        : [r0] "+&r"(r0), [r1] "+&r"(r1), [r2] "+&r"(r2), [r3] "+&r"(r3), [d0] "=&r"(d0),
        [d1] "=&r"(d1), [d2] "=&r"(d2), [d3] "=&r"(d3)
        : [y0] "r"(y[0]), [y1] "r"(y[1]), [y2] "r"(y[2]), [y3] "r"(y[3]), [m] "r"(&m), "m"(m)
        : "cc");
    return {r0, r1, r2, r3};
}

/// Computes x + y mod m, as the generic modadd(). Requires x and y below m.
[[gnu::always_inline]] inline intx::uint256 modadd(
    const intx::uint256& x, const intx::uint256& y, const Words<>& m) noexcept
{
    auto r0 = x[0];
    auto r1 = x[1];
    auto r2 = x[2];
    auto r3 = x[3];
    uint64_t c = 0;
    uint64_t d0 = 0;
    uint64_t d1 = 0;
    uint64_t d2 = 0;
    uint64_t d3 = 0;
    // The carry word c is 0 or −1: subtracting the borrow of r − m from it borrows only for c = 0
    // and r < m, which keeps r.
    asm inline(
        "addq %[y0], %[r0]\n\t"
        "adcq %[y1], %[r1]\n\t"
        "adcq %[y2], %[r2]\n\t"
        "adcq %[y3], %[r3]\n\t"
        "sbbq %[c], %[c]\n\t" SUB_UNLESS_BORROW("sbbq $0, %[c]\n\t")
        : [r0] "+&r"(r0), [r1] "+&r"(r1), [r2] "+&r"(r2), [r3] "+&r"(r3), [c] "=&r"(c),
        [d0] "=&r"(d0), [d1] "=&r"(d1), [d2] "=&r"(d2), [d3] "=&r"(d3)
        : [y0] "r"(y[0]), [y1] "r"(y[1]), [y2] "r"(y[2]), [y3] "r"(y[3]), [m] "r"(&m), "m"(m)
        : "cc");
    return {r0, r1, r2, r3};
}

/// Computes x − y mod m for m with the words m[1], m[2] and m[3] all ones, as the generic
/// modsub(). Requires x and y below m.
[[gnu::always_inline]] inline intx::uint256 modsub_pm(
    const intx::uint256& x, const intx::uint256& y, uint64_t m0) noexcept
{
    auto r0 = x[0];
    auto r1 = x[1];
    auto r2 = x[2];
    auto r3 = x[3];
    uint64_t mask = 0;
    // Adds m masked by the borrow: m0 & mask and the mask for the other words.
    asm inline(
        "subq %[y0], %[r0]\n\t"
        "sbbq %[y1], %[r1]\n\t"
        "sbbq %[y2], %[r2]\n\t"
        "sbbq %[y3], %[r3]\n\t"
        "sbbq %[mask], %[mask]\n\t"
        "andq %[mask], %[m0]\n\t"
        "addq %[m0], %[r0]\n\t"
        "adcq %[mask], %[r1]\n\t"
        "adcq %[mask], %[r2]\n\t"
        "adcq %[mask], %[r3]"
        : [r0] "+&r"(r0), [r1] "+&r"(r1), [r2] "+&r"(r2), [r3] "+&r"(r3), [mask] "=&r"(mask),
        [m0] "+&r"(m0)
        : [y0] "r"(y[0]), [y1] "r"(y[1]), [y2] "r"(y[2]), [y3] "r"(y[3])
        : "cc");
    return {r0, r1, r2, r3};
}

// NOLINTEND(hicpp-no-assembler,misc-const-correctness)
#undef SUB_UNLESS_BORROW
// The MULX_ADD macros stay defined for the modexp rows in mul_mont.cpp.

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

/// The generic reduction for mont_rows().
[[gnu::always_inline]] inline auto generic_reduce(const Words<>& m, uint64_t m_inv) noexcept
{
    assert(m[0] * m_inv == ~uint64_t{0});
    return [&m, m_inv](uint64_t& a0, uint64_t& a1, uint64_t& a2, uint64_t& a3, uint64_t& a4,
               uint64_t& a5) noexcept { reduce_row(a0, a1, a2, a3, a4, a5, m, a0 * m_inv); };
}

/// Computes mul_mont_256_generic() for any m.
[[gnu::always_inline]] inline intx::uint256 mul(
    const intx::uint256& x, const intx::uint256& y, const intx::uint256& m, uint64_t m_inv) noexcept
{
    uint64_t r0 = 0;
    uint64_t r1 = 0;
    uint64_t r2 = 0;
    uint64_t r3 = 0;
    uint64_t c = 0;
    mont_rows(r0, r1, r2, r3, c, words(&x[0]), &y[0], generic_reduce(words(&m[0]), m_inv));
    final_sub(r0, r1, r2, r3, c, words(&m[0]));
    return {r0, r1, r2, r3};
}

/// Computes mul_mont_256_generic() for the pseudo-Mersenne m = 2²⁵⁶ - c, c < 2⁶⁴.
[[gnu::always_inline]] inline intx::uint256 mul_pm(
    const intx::uint256& x, const intx::uint256& y, const intx::uint256& m, uint64_t m_inv) noexcept
{
    assert(m[0] * m_inv == ~uint64_t{0});
    assert((m[1] & m[2] & m[3]) == ~uint64_t{0});
    const auto c = -m[0];  // m = 2²⁵⁶ - c.

    uint64_t r0 = 0;
    uint64_t r1 = 0;
    uint64_t r2 = 0;
    uint64_t r3 = 0;
    uint64_t cw = 0;
    mont_rows(r0, r1, r2, r3, cw, words(&x[0]), &y[0],
        [c, m_inv](uint64_t& a0, uint64_t& a1, uint64_t& a2, uint64_t& a3, uint64_t& a4,
            uint64_t& a5) noexcept { reduce_row_pm(a1, a2, a3, a4, a5, c, a0 * m_inv); });
    final_sub(r0, r1, r2, r3, cw, words(&m[0]));
    return {r0, r1, r2, r3};
}

/// Computes mul_mont_256_generic() for m < 2²⁵⁵. With Lazy, skips the final subtraction: for x and
/// y below 2m and m < 2²⁵⁴ the result is below 2m.
template <bool Lazy = false>
[[gnu::always_inline]] inline intx::uint256 mul_sparse(
    const intx::uint256& x, const intx::uint256& y, const intx::uint256& m, uint64_t m_inv) noexcept
{
    assert(m[0] * m_inv == ~uint64_t{0});
    assert(m[3] < (uint64_t{1} << 63));
    const auto& xw = words(&x[0]);
    const auto& mw = words(&m[0]);

    // The rows rotate the accumulator: the word dropped by a reduction becomes the next top word.
    uint64_t t0 = 0;
    uint64_t t1 = 0;
    uint64_t t2 = 0;
    uint64_t t3 = 0;
    uint64_t t4 = 0;
    first_row(t0, t1, t2, t3, t4, xw, y[0]);
    reduce_row_sparse(t0, t1, t2, t3, t4, mw, t0 * m_inv);
    product_row_sparse(t1, t2, t3, t4, t0, xw, y[1]);
    reduce_row_sparse(t1, t2, t3, t4, t0, mw, t1 * m_inv);
    product_row_sparse(t2, t3, t4, t0, t1, xw, y[2]);
    reduce_row_sparse(t2, t3, t4, t0, t1, mw, t2 * m_inv);
    product_row_sparse(t3, t4, t0, t1, t2, xw, y[3]);
    reduce_row_sparse(t3, t4, t0, t1, t2, mw, t3 * m_inv);

    if constexpr (!Lazy)
        final_sub(t4, t0, t1, t2, mw);
    return {t4, t0, t1, t2};
}
}  // namespace adx_rows

/// Asm building blocks of the 4-word Montgomery multiplication with MULX, ADCX and ADOX,
/// independent of the modulus.
namespace adx
{
// NOLINTBEGIN(hicpp-no-assembler,misc-const-correctness)

// A block takes at most 14 general-purpose registers, RDX and the bases of the memory operands
// included: a function that keeps a frame pointer has no more. A function that realigns its
// stack, as GCC does for the 32-byte locals with AVX, may have fewer (see usqr()).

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
    // for t7.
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
        [lo] "+&r"(regs.lo), [hi] "+&r"(regs.hi)
        : [x0] "r"(regs.x0), [x1] "r"(regs.x1), [x2] "r"(regs.x2), [x3] "r"(regs.x3), [y2] "m"(y[2])
        : "cc", "rdx");
    asm volatile inline(
        "movq 24(%[t7]), %%rdx\n\t"
        "xorl %k[t7], %k[t7]\n\t"  //
        MUL_ADD_ROW_TOP(t3, t4, t5, t6, t7)
        : [t3] "+&r"(t3), [t4] "+&r"(t4), [t5] "+&r"(t5), [t6] "+&r"(t6), [t7] "=&r"(t7),
        [lo] "+&r"(regs.lo), [hi] "+&r"(regs.hi)
        : [x0] "r"(regs.x0), [x1] "r"(regs.x1), [x2] "r"(regs.x2), [x3] "r"(regs.x3), "[t7]"(&y[0])
        : "cc", "rdx", "memory");
}

/// Sets t0..t7 to the square x⋅x.
[[gnu::always_inline]] inline void usqr(uint64_t& t0, uint64_t& t1, uint64_t& t2, uint64_t& t3,
    uint64_t& t4, uint64_t& t5, uint64_t& t6, uint64_t& t7, Regs& regs,
    const intx::uint256& x) noexcept
{
    // The cross products xi⋅xj, i < j, are summed in t1..t6 in three rows (t7 stays 0, the carry
    // chains end with CF = OF = 0 because the partial sums fit). Then the ADCX chain doubles
    // t1..t6 into t1..t7 while the ADOX chain adds the squares xi⋅xi: 10 MULX instead of 16.
    // Two ADC chains, one after the other, would be 42 bytes shorter but a cycle slower.
    // The block takes 12 registers with RDX and the base of x: x0 is in the register of t0,
    // which only the square x0⋅x0 sets, x2 and x3 are in the registers of t5 and t6 until the
    // rows set them, and the other uses of x read memory. GCC fails to allocate 14 registers in
    // the BN254 doubling, where it realigns the stack.
    // The words are memory operands after the zero idiom: with x as register inputs, Clang 23
    // copies the words through the stack first, and the loads before the xor add 1.5 cycles on
    // Zen 3. With a pointer to x instead, GCC 15 spills the pointer and reloads it before the
    // loads of x, a load latency more in a chain of squarings.
    // clang-format off
    asm volatile inline(
        "xorl %k[t7], %k[t7]\n\t"
        "movq %[x0], %[t0]\n\t"
        "movq %[x2], %[t5]\n\t"
        "movq %[x3], %[t6]\n\t"
        "movq %[t0], %%rdx\n\t"
        "mulxq %[x1], %[t1], %[t2]\n\t"
        "mulxq %[t5], %[lo], %[t3]\n\t"
        "adcxq %[lo], %[t2]\n\t"
        "mulxq %[t6], %[lo], %[t4]\n\t"
        "adcxq %[lo], %[t3]\n\t"
        "adcxq %[t7], %[t4]\n\t"
        "movq %[x1], %%rdx\n\t"
        "mulxq %[t5], %[lo], %[hi]\n\t"
        "movl $0, %k[t5]\n\t"
        "adcxq %[lo], %[t3]\n\t"
        "adoxq %[hi], %[t4]\n\t"
        "mulxq %[t6], %[lo], %[hi]\n\t"
        "adcxq %[lo], %[t4]\n\t"
        "adoxq %[hi], %[t5]\n\t"
        "adcxq %[t7], %[t5]\n\t"
        "movq %[x2], %%rdx\n\t"
        "mulxq %[t6], %[lo], %[t6]\n\t"
        "adcxq %[lo], %[t5]\n\t"
        "adcxq %[t7], %[t6]\n\t"
        "movq %[t0], %%rdx\n\t"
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
        [t5] "=&r"(t5), [t6] "=&r"(t6), [t7] "=&r"(t7), [lo] "+&r"(regs.lo), [hi] "+&r"(regs.hi)
        : [x0] "m"(x[0]), [x1] "m"(x[1]), [x2] "m"(x[2]), [x3] "m"(x[3])
        : "cc", "rdx");
    // clang-format on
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

/// The multiplication for the pseudo-Mersenne m = 2²⁵⁶ - c, c < 2⁶⁴, from the adx blocks and
/// a pseudo-Mersenne reduction block.
namespace pm_blocks
{
// NOLINTBEGIN(hicpp-no-assembler,misc-const-correctness)
/// Sets t0..t3 to E = (T_lo + Q⋅m) / 2²⁵⁶ ≤ m for the low half T_lo = t0..t3 of a product T and
/// the quotient Q with T_lo + Q⋅m ≡ 0 mod 2²⁵⁶. Then (T + Q⋅m) / 2²⁵⁶ = T_hi + E.
/// Requires m_inv = −m⁻¹ mod 2⁶⁴.
[[gnu::always_inline]] inline void reduce(uint64_t& t0, uint64_t& t1, uint64_t& t2, uint64_t& t3,
    const uint64_t& c, const uint64_t& m_inv) noexcept
{
    // Q⋅m = Q⋅2²⁵⁶ − Q⋅c and Q⋅c ≡ T_lo mod 2²⁵⁶, so E = Q − K for the top word K of Q⋅c.
    // With the halves h_i:l_i of q_i⋅c, the word i of Q⋅c is l_i + h_(i−1) + carry and equals t_i,
    // so l_i = t_i − h_(i−1) − borrow, the borrows are the carries and q_i = l_i⋅m_inv.
    // K = h_3 + the last borrow. IMUL sets the flags: b keeps the borrow as a mask meanwhile.
    uint64_t h = 0;
    uint64_t b = 0;
    asm inline(
        "imulq %[minv], %[t0]\n\t"
        "movq %[t0], %%rdx\n\t"
        "mulxq %[c], %[h], %[h]\n\t"
        "subq %[h], %[t1]\n\t"
        "sbbq %[b], %[b]\n\t"
        "imulq %[minv], %[t1]\n\t"
        "movq %[t1], %%rdx\n\t"
        "mulxq %[c], %[h], %[h]\n\t"
        "addq %[b], %[b]\n\t"
        "sbbq %[h], %[t2]\n\t"
        "sbbq %[b], %[b]\n\t"
        "imulq %[minv], %[t2]\n\t"
        "movq %[t2], %%rdx\n\t"
        "mulxq %[c], %[h], %[h]\n\t"
        "addq %[b], %[b]\n\t"
        "sbbq %[h], %[t3]\n\t"
        "sbbq %[b], %[b]\n\t"
        "imulq %[minv], %[t3]\n\t"
        "movq %[t3], %%rdx\n\t"
        "mulxq %[c], %[h], %[h]\n\t"
        "subq %[b], %[h]\n\t"
        "subq %[h], %[t0]\n\t"
        "sbbq $0, %[t1]\n\t"
        "sbbq $0, %[t2]\n\t"
        "sbbq $0, %[t3]"
        : [t0] "+&r"(t0), [t1] "+&r"(t1), [t2] "+&r"(t2), [t3] "+&r"(t3), [h] "=&r"(h), [b] "=&r"(b)
        : [c] "m"(c), [minv] "m"(m_inv)
        : "cc", "rdx");
}
// NOLINTEND(hicpp-no-assembler,misc-const-correctness)

/// Computes adx_rows::mul_pm(x, y, m, m_inv), given c = −m[0]: SOS with one reduction pass.
[[gnu::always_inline]] inline intx::uint256 mul_sos(const intx::uint256& x, const intx::uint256& y,
    const intx::uint256& m, const uint64_t& c, const uint64_t& m_inv) noexcept
{
    // SOS (Koç, Acar, Kaliski, IEEE Micro 1996): the full product T = x⋅y first, then the
    // reduction of its low half. Departs from it in the reduction: the quotient words come from
    // the high halves of q_i⋅c alone, in one borrow chain, instead of a q⋅m product per word.
    adx::Regs regs{x};
    uint64_t t0 = 0;
    uint64_t t1 = 0;
    uint64_t t2 = 0;
    uint64_t t3 = 0;
    uint64_t t4 = 0;
    uint64_t t5 = 0;
    uint64_t t6 = 0;
    uint64_t t7 = 0;
    adx::umul(t0, t1, t2, t3, t4, t5, t6, t7, regs, y);
    reduce(t0, t1, t2, t3, c, m_inv);
    uint64_t cw = 0;
    adx::add(t4, t5, t6, t7, cw, t0, t1, t2, t3);
    adx_rows::final_sub(t4, t5, t6, t7, cw, adx_rows::words(&m[0]));
    return {t4, t5, t6, t7};
}

/// Computes mul_sos(x, x) with the squaring product.
[[gnu::always_inline]] inline intx::uint256 sqr_sos(const intx::uint256& x, const intx::uint256& m,
    const uint64_t& c, const uint64_t& m_inv) noexcept
{
    adx::Regs regs{x};
    uint64_t t0 = 0;
    uint64_t t1 = 0;
    uint64_t t2 = 0;
    uint64_t t3 = 0;
    uint64_t t4 = 0;
    uint64_t t5 = 0;
    uint64_t t6 = 0;
    uint64_t t7 = 0;
    adx::usqr(t0, t1, t2, t3, t4, t5, t6, t7, regs, x);
    reduce(t0, t1, t2, t3, c, m_inv);
    uint64_t cw = 0;
    adx::add(t4, t5, t6, t7, cw, t0, t1, t2, t3);
    adx_rows::final_sub(t4, t5, t6, t7, cw, adx_rows::words(&m[0]));
    return {t4, t5, t6, t7};
}
}  // namespace pm_blocks

/// The squaring for m < 2²⁵⁴ from the adx blocks and a reduction block.
namespace sparse_blocks
{
// NOLINTBEGIN(hicpp-no-assembler,misc-const-correctness)
// clang-format off
/// Adds q⋅m[] for q = ti⋅m_inv to ti..t4 and the pending carry c to t4, then sets c to the carry
/// out of t4. The high half of q⋅m[3] is below 2⁶² for m[3] < 2⁶², so it absorbs the CF carry
/// and c.
#define SPARSE_REDUCE_ROW(ti, t1, t2, t3, t4)  \
    "movq %[" #ti "], %%rdx\n\t"              \
    "imulq %[minv], %%rdx\n\t"                \
    "xorl %k[lo], %k[lo]\n\t"                 \
    "mulxq (%[m]), %[lo], %[hi]\n\t"          \
    "adcxq %[lo], %[" #ti "]\n\t"             \
    "adoxq %[hi], %[" #t1 "]\n\t"             \
    "mulxq 8(%[m]), %[lo], %[hi]\n\t"         \
    "adcxq %[lo], %[" #t1 "]\n\t"             \
    "adoxq %[hi], %[" #t2 "]\n\t"             \
    "mulxq 16(%[m]), %[lo], %[hi]\n\t"        \
    "adcxq %[lo], %[" #t2 "]\n\t"             \
    "adoxq %[hi], %[" #t3 "]\n\t"             \
    "mulxq 24(%[m]), %[lo], %[hi]\n\t"        \
    "adcxq %[lo], %[" #t3 "]\n\t"             \
    "adcxq %[c], %[hi]\n\t"                   \
    "movl $0, %k[c]\n\t"                      \
    "adoxq %[hi], %[" #t4 "]\n\t"             \
    "adoxq %[c], %[c]\n\t"
// clang-format on

/// Sets t4..t7 to (T + Q⋅m) / 2²⁵⁶ for the product T = t0..t7 and the Q with T + Q⋅m ≡ 0
/// mod 2²⁵⁶, by four reduction rows. Requires T < m⋅2²⁵⁶, m < 2²⁵⁴ and m_inv = −m⁻¹ mod 2⁶⁴.
/// The result is below 2m.
[[gnu::always_inline]] inline void reduce(uint64_t& t0, uint64_t& t1, uint64_t& t2, uint64_t& t3,
    uint64_t& t4, uint64_t& t5, uint64_t& t6, uint64_t& t7, const adx_rows::Words<>& m,
    const uint64_t& m_inv) noexcept
{
    // The carry out of the last row is 0 because the result is below 2²⁵⁶.
    uint64_t lo = 0;
    uint64_t hi = 0;
    uint64_t c = 0;
    asm inline(SPARSE_REDUCE_ROW(t0, t1, t2, t3, t4) SPARSE_REDUCE_ROW(t1, t2, t3, t4, t5)
            SPARSE_REDUCE_ROW(t2, t3, t4, t5, t6) SPARSE_REDUCE_ROW(t3, t4, t5, t6, t7)
        : [t0] "+&r"(t0), [t1] "+&r"(t1), [t2] "+&r"(t2), [t3] "+&r"(t3), [t4] "+&r"(t4),
        [t5] "+&r"(t5), [t6] "+&r"(t6), [t7] "+&r"(t7), [lo] "=&r"(lo), [hi] "=&r"(hi), [c] "+&r"(c)
        : [m] "r"(&m), "m"(m), [minv] "m"(m_inv)
        : "cc", "rdx");
}
#undef SPARSE_REDUCE_ROW
// NOLINTEND(hicpp-no-assembler,misc-const-correctness)

/// Computes the Montgomery square x⋅x⋅2⁻²⁵⁶ mod m for m < 2²⁵⁴ and x < 2m: SOS (Koç, Acar,
/// Kaliski, IEEE Micro 1996) with the squaring product. The result is below 2m.
[[gnu::always_inline]] inline intx::uint256 sqr_sos(
    const intx::uint256& x, const intx::uint256& m, const uint64_t& m_inv) noexcept
{
    assert(m[3] < (uint64_t{1} << 62));
    adx::Regs regs{x};
    uint64_t t0 = 0;
    uint64_t t1 = 0;
    uint64_t t2 = 0;
    uint64_t t3 = 0;
    uint64_t t4 = 0;
    uint64_t t5 = 0;
    uint64_t t6 = 0;
    uint64_t t7 = 0;
    adx::usqr(t0, t1, t2, t3, t4, t5, t6, t7, regs, x);
    reduce(t0, t1, t2, t3, t4, t5, t6, t7, adx_rows::words(&m[0]), m_inv);
    return {t4, t5, t6, t7};
}
}  // namespace sparse_blocks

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

/// The ModArith for the modulus M with the multiplication kernels inlined. Requires the BMI2 and
/// ADX instructions, except in the constant evaluation.
template <const intx::uint256& M>
class ModArithAdx : public ModArith<intx::uint256>
{
    static constexpr auto M_INV = compute_mont_mod_inv(M);

    /// The c of a pseudo-Mersenne M = 2²⁵⁶ - c, for the kernels that read it from memory.
    static constexpr auto PM_C = -M[0];

    /// Whether the internal values are any values below 2M congruent to the Montgomery form.
    /// For M < 2²⁵⁴ the multiplication of such values gives such a value without the final
    /// subtraction.
    static constexpr bool LAZY = M[3] < (uint64_t{1} << 62);

    static constexpr auto M2 = M + M;

public:
    constexpr explicit ModArithAdx(const intx::uint256& mod) noexcept : ModArith{mod}
    {
        assert(mod == M);
    }

    /// Performs a modular multiplication of values in the internal form.
    [[gnu::always_inline]] constexpr intx::uint256 mul(
        const intx::uint256& x, const intx::uint256& y) const noexcept
    {
        if (std::is_constant_evaluated())
            return ModArith::mul(x, y);

        // The kernels as selected in ModArith::mul(), at compile time: GCC sizes up the code for
        // inlining before it folds a selection on the modulus value.
        if constexpr ((M[1] & M[2] & M[3]) == ~uint64_t{0})
            return pm_blocks::mul_sos(x, y, M, PM_C, M_INV);
        else if constexpr (M == P256_FIELD_PRIME)
        {
            if constexpr (P256_SOS)
                return p256_blocks::mul_sos(x, y);
            else
                return p256_blocks::mul_cios(x, y);
        }
        else if constexpr (M[3] < (uint64_t{1} << 63))
            return adx_rows::mul_sparse<LAZY>(x, y, M, M_INV);
        else
            return adx_rows::mul(x, y, M, M_INV);
    }

    /// Performs a modular squaring of a value in the internal form.
    [[gnu::always_inline]] constexpr intx::uint256 sqr(const intx::uint256& x) const noexcept
    {
        if (std::is_constant_evaluated())
            return ModArith::mul(x, x);

        if constexpr ((M[1] & M[2] & M[3]) == ~uint64_t{0})
            return pm_blocks::sqr_sos(x, M, PM_C, M_INV);
        else if constexpr (M == P256_FIELD_PRIME)
            return p256_blocks::sqr_sos(x);
        else if constexpr (LAZY)
            return sparse_blocks::sqr_sos(x, M, M_INV);
        else
            return mul(x, x);
    }

    /// Computes r0 = x0⋅y0 − x1⋅y1 and r1 = x0⋅y1 + x1⋅y0, the coefficients of the product
    /// (x0 + x1⋅u)⋅(y0 + y1⋅u) for u² = −1, of values in the internal form, with one Montgomery
    /// reduction per coefficient. The method is Algorithm 2 with Option 2 from D. F. Aranha et al.,
    /// "Faster Explicit Formulas for Computing Pairings over Ordinary Curves", ePrint 2010/526,
    /// followed by the reductions. The results may alias the arguments.
    [[gnu::always_inline]] void mul_complex(intx::uint256& r0, intx::uint256& r1,
        const intx::uint256& x0, const intx::uint256& x1, const intx::uint256& y0,
        const intx::uint256& y1) const noexcept
        requires LAZY
    {
        // The 512-bit values are in separate words: GCC copies the intx::uint512 values with
        // 16-byte loads, which miss the store forwarding from the 8-byte stores of their words.
        uint64_t a0 = 0;
        uint64_t a1 = 0;
        uint64_t a2 = 0;
        uint64_t a3 = 0;
        uint64_t a4 = 0;
        uint64_t a5 = 0;
        uint64_t a6 = 0;
        uint64_t a7 = 0;
        adx::Regs ra{x0};
        adx::umul(a0, a1, a2, a3, a4, a5, a6, a7, ra, y0);
        uint64_t b0 = 0;
        uint64_t b1 = 0;
        uint64_t b2 = 0;
        uint64_t b3 = 0;
        uint64_t b4 = 0;
        uint64_t b5 = 0;
        uint64_t b6 = 0;
        uint64_t b7 = 0;
        adx::Regs rb{x1};
        adx::umul(b0, b1, b2, b3, b4, b5, b6, b7, rb, y1);

        // Unlike in the method, the values are below 2M, not M. Still, a − b is in (−4M², 4M²),
        // and adding M⋅2²⁵⁶ if negative (Option 2) keeps it below M⋅2²⁵⁶, as 4M < 2²⁵⁶.
        uint64_t d0 = 0;
        uint64_t d1 = 0;
        uint64_t d2 = 0;
        uint64_t d3 = 0;
        uint64_t d4 = 0;
        uint64_t d5 = 0;
        uint64_t d6 = 0;
        uint64_t d7 = 0;
        bool borrow = false;
        std::tie(d0, borrow) = intx::subc(a0, b0, borrow);
        std::tie(d1, borrow) = intx::subc(a1, b1, borrow);
        std::tie(d2, borrow) = intx::subc(a2, b2, borrow);
        std::tie(d3, borrow) = intx::subc(a3, b3, borrow);
        std::tie(d4, borrow) = intx::subc(a4, b4, borrow);
        std::tie(d5, borrow) = intx::subc(a5, b5, borrow);
        std::tie(d6, borrow) = intx::subc(a6, b6, borrow);
        std::tie(d7, borrow) = intx::subc(a7, b7, borrow);
        const auto mask = uint64_t{0} - borrow;
        bool carry = false;
        std::tie(d4, carry) = intx::addc(d4, M[0] & mask, carry);
        std::tie(d5, carry) = intx::addc(d5, M[1] & mask, carry);
        std::tie(d6, carry) = intx::addc(d6, M[2] & mask, carry);
        std::tie(d7, carry) = intx::addc(d7, M[3] & mask, carry);
        sparse_blocks::reduce(d0, d1, d2, d3, d4, d5, d6, d7, adx_rows::words(&M[0]), M_INV);

        // The sums below 4M fit without a reduction. Then (x0 + x1)⋅(y0 + y1) − a − b =
        // x0⋅y1 + x1⋅y0 is below 8M² < 2M⋅2²⁵⁶, so its reduction is below 3M: unlike in the method,
        // one subtraction of M follows, to bring it below 2M.
        uint64_t s0 = 0;
        uint64_t s1 = 0;
        uint64_t s2 = 0;
        uint64_t s3 = 0;
        uint64_t s4 = 0;
        uint64_t s5 = 0;
        uint64_t s6 = 0;
        uint64_t s7 = 0;
        carry = false;
        std::tie(s0, carry) = intx::addc(a0, b0, carry);
        std::tie(s1, carry) = intx::addc(a1, b1, carry);
        std::tie(s2, carry) = intx::addc(a2, b2, carry);
        std::tie(s3, carry) = intx::addc(a3, b3, carry);
        std::tie(s4, carry) = intx::addc(a4, b4, carry);
        std::tie(s5, carry) = intx::addc(a5, b5, carry);
        std::tie(s6, carry) = intx::addc(a6, b6, carry);
        std::tie(s7, carry) = intx::addc(a7, b7, carry);
        uint64_t e0 = 0;
        uint64_t e1 = 0;
        uint64_t e2 = 0;
        uint64_t e3 = 0;
        uint64_t e4 = 0;
        uint64_t e5 = 0;
        uint64_t e6 = 0;
        uint64_t e7 = 0;
        adx::Regs re{x0 + x1};
        adx::umul(e0, e1, e2, e3, e4, e5, e6, e7, re, y0 + y1);
        borrow = false;
        std::tie(e0, borrow) = intx::subc(e0, s0, borrow);
        std::tie(e1, borrow) = intx::subc(e1, s1, borrow);
        std::tie(e2, borrow) = intx::subc(e2, s2, borrow);
        std::tie(e3, borrow) = intx::subc(e3, s3, borrow);
        std::tie(e4, borrow) = intx::subc(e4, s4, borrow);
        std::tie(e5, borrow) = intx::subc(e5, s5, borrow);
        std::tie(e6, borrow) = intx::subc(e6, s6, borrow);
        std::tie(e7, borrow) = intx::subc(e7, s7, borrow);
        sparse_blocks::reduce(e0, e1, e2, e3, e4, e5, e6, e7, adx_rows::words(&M[0]), M_INV);
        adx_rows::final_sub(e4, e5, e6, e7, adx_rows::words(&M[0]));

        // The results are output parameters: GCC 15 copies a returned pair with 16-byte loads,
        // which miss the store forwarding from the 8-byte stores of its words.
        r0 = {d4, d5, d6, d7};
        r1 = {e4, e5, e6, e7};
    }

    /// Computes 9x + y of values in the internal form.
    [[gnu::always_inline]] static constexpr intx::uint256 mul9_add(
        const intx::uint256& x, const intx::uint256& y) noexcept
        requires LAZY
    {
        return modmuladd9<true>(x, y, M);
    }

    /// Computes 9x − y of values in the internal form.
    [[gnu::always_inline]] static constexpr intx::uint256 mul9_sub(
        const intx::uint256& x, const intx::uint256& y) noexcept
        requires LAZY
    {
        return modmuladd9<true>(x, M2 - y, M);
    }

    /// Performs a modular addition of values in the internal form.
    [[gnu::always_inline]] constexpr intx::uint256 add(
        const intx::uint256& x, const intx::uint256& y) const noexcept
    {
        if constexpr (LAZY)
            return adx_rows::add(x, y, adx_rows::words(&M2[0]));
        else if constexpr (M == P256_FIELD_PRIME)
            return ModArith::add(x, y);
        else
            return adx_rows::modadd(x, y, adx_rows::words(&M[0]));
    }

    /// Performs a modular subtraction of values in the internal form.
    [[gnu::always_inline]] constexpr intx::uint256 sub(
        const intx::uint256& x, const intx::uint256& y) const noexcept
    {
        if constexpr (LAZY)
            return modsub(x, y, M2);
        else if constexpr ((M[1] & M[2] & M[3]) == ~uint64_t{0})
            return adx_rows::modsub_pm(x, y, M[0]);
        else
            return ModArith::sub(x, y);
    }

    /// Reduces a value in the internal form to [0, M).
    [[gnu::always_inline]] constexpr intx::uint256 reduce(const intx::uint256& x) const noexcept
    {
        // The internal values are below 2M for LAZY and for P-256 (as 2²⁵⁶ < 2M), and below M
        // otherwise.
        if constexpr (LAZY || M == P256_FIELD_PRIME)
        {
            // GCC vectorizes the selection in C with 16-byte loads which miss the store forwarding.
            auto r0 = x[0];
            auto r1 = x[1];
            auto r2 = x[2];
            auto r3 = x[3];
            adx_rows::final_sub(r0, r1, r2, r3, adx_rows::words(&M[0]));
            return {r0, r1, r2, r3};
        }
        else
            return x;
    }

    /// Computes the modular inverse of a value in the internal form, see ModArith::inv().
    constexpr intx::uint256 inv(const intx::uint256& x) const noexcept
    {
        if constexpr (LAZY)
            return ModArith::inv(reduce(x));
        else
            return ModArith::inv(x);
    }
};
}  // namespace evmone::crypto
#endif
