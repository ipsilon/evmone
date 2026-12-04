// evmone: Fast Ethereum Virtual Machine implementation
// Copyright 2026 The evmone Authors.
// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <intx/intx.hpp>

#ifdef __x86_64__
namespace evmone::crypto
{
/// The P-256 field prime 2²⁵⁶ - 2²²⁴ + 2¹⁹² + 2⁹⁶ - 1.
inline constexpr intx::uint256 P256_FIELD_PRIME{
    0xffffffffffffffff, 0x00000000ffffffff, 0, 0xffffffff00000001};

[[gnu::visibility("hidden")]] extern const bool cpu_has_adx;

[[gnu::noinline]] intx::uint256 mul_mont_256_generic(const intx::uint256& x, const intx::uint256& y,
    const intx::uint256& m, uint64_t m_inv) noexcept;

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
}  // namespace evmone::crypto
#endif
