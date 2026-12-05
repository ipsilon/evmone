// evmone: Fast Ethereum Virtual Machine implementation
// Copyright 2026 The evmone Authors.
// SPDX-License-Identifier: Apache-2.0

#include "modarith.hpp"
#include "mulmod.hpp"
#include <algorithm>
#include <array>
#include <utility>

#ifdef __x86_64__
#include <cpuid.h>
#endif

#if defined(__x86_64__) || defined(__aarch64__)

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

namespace evmone::crypto
{
namespace
{
#ifdef __x86_64__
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

/// Adds x[]⋅yi to the sparse accumulator a0..a3, the top word goes to a4.
[[gnu::always_inline]] inline void product_row_sparse(uint64_t& a0, uint64_t& a1, uint64_t& a2,
    uint64_t& a3, uint64_t& a4, const Words<>& x, uint64_t yi) noexcept
{
    uint64_t lo = 0;
    uint64_t hi = 0;
    asm("xorl %k[a4], %k[a4]\n\t" MULX_ADD_ROW4(x, a4)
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
    asm("xorl %k[lo], %k[lo]\n\t" MULX_ADD_ROW4(m, a0)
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
    asm("mulxq %[c], %[h], %[h]\n\t"  // The high word of q⋅c.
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
    asm(SUB_UNLESS_BORROW("sbbq $0, %[c]\n\t")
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
    asm(SUB_UNLESS_BORROW("")
        : [r0] "+r"(r0), [r1] "+r"(r1), [r2] "+r"(r2), [r3] "+r"(r3), [d0] "=&r"(d0),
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

/// The generic reduction for mont_rows().
[[gnu::always_inline]] inline auto generic_reduce(const Words<>& m, uint64_t m_inv) noexcept
{
    assert(m[0] * m_inv == ~uint64_t{0});
    return [&m, m_inv](uint64_t& a0, uint64_t& a1, uint64_t& a2, uint64_t& a3, uint64_t& a4,
               uint64_t& a5) noexcept { reduce_row(a0, a1, a2, a3, a4, a5, m, a0 * m_inv); };
}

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
    // live, they are 15, all there are, so the compilers spill the result pointer instead of
    // keeping it in a register.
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
    // in-out operands, they cost GCC 16 two more instructions.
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
    asm("xorl %k[t7], %k[t7]\n\t"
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
    asm("addq %[b0], %[a0]\n\t"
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

/// Subtracts p from r0..r3 if r ≥ p, by adding 2²⁵⁶ − p with the carry word c, which is non-zero
/// if r ≥ 2²⁵⁶: the carry out means r ≥ p. Requires r < 2p.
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

/// Computes the Montgomery product x⋅y⋅2⁻²⁵⁶ mod p for x, y < p: CIOS with ADCX reductions
/// except the last one. The result is less than p.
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

/// Computes the Montgomery product x⋅y⋅2⁻²⁵⁶ mod p for x, y < p: SOS with one P-256 specific
/// reduction pass. The result is less than p.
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
    sub_p_by_add(t4, t5, t6, t7, c, regs);
    return {t4, t5, t6, t7};
}

/// Computes the Montgomery square x⋅x⋅2⁻²⁵⁶ mod p for x < p as mul_sos(x, x), with the
/// squaring product. The result is less than p.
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
    sub_p_by_add(t4, t5, t6, t7, c, regs);
    return {t4, t5, t6, t7};
}
}  // namespace p256_blocks

/// Whether the P-256 kernel is built from the SOS blocks, else from the CIOS blocks.
// SOS takes 20 MULX instead of 24, but in p256verify the two are within 3%.
inline constexpr bool P256_SOS = true;

EVMONE_PRESERVE_NONE intx::uint256 mul_mont_256_adx(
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

EVMONE_PRESERVE_NONE intx::uint256 mul_mont_256_pm_adx(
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

[[clang::no_sanitize("coverage")]]
EVMONE_PRESERVE_NONE intx::uint256 mul_mont_256_p256_adx(
    const intx::uint256& x, const intx::uint256& y, const intx::uint256& m, uint64_t m_inv) noexcept
{
    assert(m == P256_FIELD_PRIME);
    assert(m_inv == 1);
    (void)m;
    (void)m_inv;
    if constexpr (P256_SOS)
        return p256_blocks::mul_sos(x, y);
    else
        return p256_blocks::mul_cios(x, y);
}

[[clang::no_sanitize("coverage")]]
EVMONE_PRESERVE_NONE intx::uint256 sqr_mont_256_p256_adx(
    const intx::uint256& x, const intx::uint256& m, uint64_t m_inv) noexcept
{
    assert(m == P256_FIELD_PRIME);
    assert(m_inv == 1);
    (void)m;
    (void)m_inv;
    return p256_blocks::sqr_sos(x);
}

EVMONE_PRESERVE_NONE intx::uint256 mul_mont_256_sparse_adx(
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

    final_sub(t4, t0, t1, t2, mw);
    return {t4, t0, t1, t2};
}
#endif

// The almost Montgomery multiplication for any number of words n, for modexp: CIOS with the rows
// in blocks of R ≤ 4 words of y. A block goes over x and m in chunks of W ≤ 4 words: a chunk adds
// the products of all the block's rows to a window of registers, stores the words that are done
// and passes the others as the carry into the next chunk. The lowest chunk computes the block's
// factors q. The first block takes n mod 4 rows and the last chunk n mod 4 words (4 instead of 0).
// The accumulator is r[] and its top word, at most 1. For n ≤ 4 the whole multiplication is a
// single chunk of a single block, all in registers.

#ifdef __x86_64__
// NOLINTBEGIN(hicpp-no-assembler,misc-const-correctness)
// clang-format off
#define SET_ROW1 "mulxq (%[s]), %[a0], %[a1]"
#define SET_ROW2 SET_ROW1 "\n\t"                                                      \
    "mulxq 8(%[s]), %[lo], %[a2]\n\t" "addq %[lo], %[a1]\n\t" "adcq $0, %[a2]"
#define SET_ROW3 SET_ROW1 "\n\t"                                                      \
    "mulxq 8(%[s]), %[lo], %[a2]\n\t" "addq %[lo], %[a1]\n\t"                       \
    "mulxq 16(%[s]), %[lo], %[a3]\n\t" "adcq %[lo], %[a2]\n\t" "adcq $0, %[a3]"
#define SET_ROW4 SET_ROW1 "\n\t"                                                      \
    "mulxq 8(%[s]), %[lo], %[a2]\n\t" "addq %[lo], %[a1]\n\t"                       \
    "mulxq 16(%[s]), %[lo], %[a3]\n\t" "adcq %[lo], %[a2]\n\t"                      \
    "mulxq 24(%[s]), %[lo], %[a4]\n\t" "adcq %[lo], %[a3]\n\t" "adcq $0, %[a4]"

#define ROW_OPERANDS1(c) [a0] c(a[P]), [a1] c(a[P + 1])
#define ROW_OPERANDS2(c) ROW_OPERANDS1(c), [a2] c(a[P + 2])
#define ROW_OPERANDS3(c) ROW_OPERANDS2(c), [a3] c(a[P + 3])
#define ROW_OPERANDS4(c) ROW_OPERANDS3(c), [a4] c(a[P + 4])

#define ADD_T1(top) "addq %[t0], %[a0]\n\t" "adcq " top ", %[a1]\n\t" "adcq $0, %[a2]\n\t" "adcq $0, %[a3]\n\t" "adcq $0, %[a4]"
#define ADD_T2(top) "addq %[t0], %[a0]\n\t" "adcq %[t1], %[a1]\n\t" "adcq " top ", %[a2]\n\t" "adcq $0, %[a3]\n\t" "adcq $0, %[a4]"
#define ADD_T3(top) "addq %[t0], %[a0]\n\t" "adcq %[t1], %[a1]\n\t" "adcq %[t2], %[a2]\n\t" "adcq " top ", %[a3]\n\t" "adcq $0, %[a4]"
#define ADD_T4(top) "addq %[t0], %[a0]\n\t" "adcq %[t1], %[a1]\n\t" "adcq %[t2], %[a2]\n\t" "adcq %[t3], %[a3]\n\t" "adcq " top ", %[a4]"
#define T_OPERANDS1 [t0] "m"(t[0])
#define T_OPERANDS2 T_OPERANDS1, [t1] "m"(t[1])
#define T_OPERANDS3 T_OPERANDS2, [t2] "m"(t[2])
#define T_OPERANDS4 T_OPERANDS3, [t3] "m"(t[3])
// clang-format on

/// The rows of W-word chunks s[] times the multiplier y in RDX, on the words a[P..P+W+1] of a
/// window.
template <size_t W>
struct Row;

#define DEFINE_ROW(W)                                                                              \
    template <>                                                                                    \
    struct Row<W>                                                                                  \
    {                                                                                              \
        /** Sets a[P..P+W] = s[]⋅y. */                                                             \
        template <size_t P, size_t K>                                                              \
        [[gnu::always_inline]] static void set(                                                    \
            std::array<uint64_t, K>& a, const uint64_t* s, uint64_t y) noexcept                    \
        {                                                                                          \
            [[maybe_unused]] uint64_t lo = 0;                                                      \
            asm(SET_ROW##W                                                                         \
                : ROW_OPERANDS##W("=&r"), [lo] "=&r"(lo)                                           \
                : [s] "r"(s), "d"(y), "m"(words<W>(s))                                             \
                : "cc");                                                                           \
        }                                                                                          \
        /** Adds s[]⋅y to a[P..P+W], the carry goes to a[P+W+1]. */                                \
        template <size_t P, size_t K>                                                              \
        [[gnu::always_inline]] static void add_new(                                                \
            std::array<uint64_t, K>& a, const uint64_t* s, uint64_t y) noexcept                    \
        {                                                                                          \
            uint64_t lo = 0;                                                                       \
            uint64_t hi = 0;                                                                       \
            asm("xorl %k[top], %k[top]\n\t" MULX_ADD_ROW##W(s, top) "adoxq %[top], %[top]"         \
                : ROW_OPERANDS##W("+r"), [top] "=&r"(a[P + (W) + 1]), [lo] "=&r"(lo),              \
                [hi] "=&r"(hi)                                                                     \
                : [s] "r"(s), "d"(y), "m"(words<W>(s))                                             \
                : "cc");                                                                           \
        }                                                                                          \
        /** Adds s[]⋅y to a[P..P+W+1] where y makes a[P] 0. */                                     \
        template <size_t P, size_t K>                                                              \
        [[gnu::always_inline]] static void add_cancel(                                             \
            std::array<uint64_t, K>& a, const uint64_t* s, uint64_t y) noexcept                    \
        {                                                                                          \
            uint64_t lo = 0;                                                                       \
            uint64_t hi = 0;                                                                       \
            asm("xorl %k[lo], %k[lo]\n\t" MULX_ADD_ROW##W(s, a0) "adoxq %[a0], %[top]"             \
                : ROW_OPERANDS##W("+&r"), [top] "+r"(a[P + (W) + 1]), [lo] "=&r"(lo),              \
                [hi] "=&r"(hi)                                                                     \
                : [s] "r"(s), "d"(y), "m"(words<W>(s))                                             \
                : "cc");                                                                           \
        }                                                                                          \
        /** Adds s[]⋅y to a[P..P+W] where y makes a[P] 0, the carry goes to a[P+W+1]. */           \
        template <size_t P, size_t K>                                                              \
        [[gnu::always_inline]] static void add_cancel_new(                                         \
            std::array<uint64_t, K>& a, const uint64_t* s, uint64_t y) noexcept                    \
        {                                                                                          \
            uint64_t lo = 0;                                                                       \
            uint64_t hi = 0;                                                                       \
            asm("xorl %k[top], %k[top]\n\t" MULX_ADD_ROW##W(s, a0) "adoxq %[a0], %[top]"           \
                : ROW_OPERANDS##W("+&r"), [top] "=&r"(a[P + (W) + 1]), [lo] "=&r"(lo),             \
                [hi] "=&r"(hi)                                                                     \
                : [s] "r"(s), "d"(y), "m"(words<W>(s))                                             \
                : "cc");                                                                           \
        }                                                                                          \
        /** Adds s[]⋅y to a[P..P+W+1]. */                                                          \
        template <size_t P, size_t K>                                                              \
        [[gnu::always_inline]] static void add(                                                    \
            std::array<uint64_t, K>& a, const uint64_t* s, uint64_t y) noexcept                    \
        {                                                                                          \
            uint64_t lo = 0;                                                                       \
            uint64_t hi = 0;                                                                       \
            uint64_t z = 0;                                                                        \
            asm("xorl %k[z], %k[z]\n\t" MULX_ADD_ROW##W(s, z) "adoxq %[z], %[top]"                 \
                : ROW_OPERANDS##W("+r"), [top] "+r"(a[P + (W) + 1]), [lo] "=&r"(lo),               \
                [hi] "=&r"(hi), [z] "=&r"(z)                                                       \
                : [s] "r"(s), "d"(y), "m"(words<W>(s))                                             \
                : "cc");                                                                           \
        }                                                                                          \
        /** Adds t[0..W-1] to a[0..4]. */                                                          \
        template <size_t K>                                                                        \
        [[gnu::always_inline]] static void add_t(                                                  \
            std::array<uint64_t, K>& a, const uint64_t* t) noexcept                                \
        {                                                                                          \
            static constexpr size_t P = 0;                                                         \
            asm(ADD_T##W("$0") : ROW_OPERANDS4("+&r") : T_OPERANDS##W : "cc");                     \
        }                                                                                          \
        /** Adds t[0..W-1] and top⋅2^(64W) to a[0..4]. */                                          \
        template <size_t K>                                                                        \
        [[gnu::always_inline]] static void add_t_top(                                              \
            std::array<uint64_t, K>& a, const uint64_t* t, uint64_t top) noexcept                  \
        {                                                                                          \
            static constexpr size_t P = 0;                                                         \
            asm(ADD_T##W("%[top]") : ROW_OPERANDS4("+&r") : T_OPERANDS##W, [top] "r"(top) : "cc"); \
        }                                                                                          \
    };

DEFINE_ROW(1)
DEFINE_ROW(2)
DEFINE_ROW(3)
DEFINE_ROW(4)

/// Adds h[] to a[W+1..4] for W < 4 and propagates the carry up to a[W+4].
template <size_t W, size_t K, size_t H>
[[gnu::always_inline]] inline void add_high(
    std::array<uint64_t, K>& a, const std::array<uint64_t, H>& h) noexcept
{
    static constexpr size_t P = W + 1;
    if constexpr (W == 1)
    {
        asm("addq %[h0], %[a0]\n\tadcq %[h1], %[a1]\n\tadcq %[h2], %[a2]\n\tadcq $0, %[a3]"
            : ROW_OPERANDS3("+&r")
            : [h0] "r"(h[0]), [h1] "r"(h[1]), [h2] "r"(h[2])
            : "cc");
    }
    else if constexpr (W == 2)
    {
        asm("addq %[h0], %[a0]\n\tadcq %[h1], %[a1]\n\tadcq $0, %[a2]\n\tadcq $0, %[a3]"
            : ROW_OPERANDS3("+&r")
            : [h0] "r"(h[0]), [h1] "r"(h[1])
            : "cc");
    }
    else
    {
        asm("addq %[h0], %[a0]\n\tadcq $0, %[a1]\n\tadcq $0, %[a2]\n\tadcq $0, %[a3]"
            : ROW_OPERANDS3("+&r")
            : [h0] "r"(h[0])
            : "cc");
    }
}

// clang-format off
/// Adds s[i]⋅rdx to the accumulator for s[i] in a register, as MULX_ADD().
#define MULX_ADD_REG(i, dl, dh)                \
    "mulxq %[s" #i "], %[lo], %[hi]\n\t"       \
    "adcxq %[lo], %[" #dl "]\n\t"              \
    "adoxq %[hi], %[" #dh "]\n\t"
#define SET_ROW_REG                                                       \
    "mulxq %[s0], %[a0], %[a1]\n\t"                                       \
    "mulxq %[s1], %[lo], %[a2]\n\t" "addq %[lo], %[a1]\n\t"               \
    "mulxq %[s2], %[lo], %[a3]\n\t" "adcq %[lo], %[a2]\n\t"               \
    "mulxq %[s3], %[lo], %[a4]\n\t" "adcq %[lo], %[a3]\n\t" "adcq $0, %[a4]"
#define ADD_ROW_REG                                                                \
    "xorl %k[top], %k[top]\n\t"                                                    \
    MULX_ADD_REG(0, a0, a1) MULX_ADD_REG(1, a1, a2) MULX_ADD_REG(2, a2, a3)         \
    "mulxq %[s3], %[lo], %[hi]\n\t" "adcxq %[lo], %[a3]\n\t" "adcxq %[top], %[hi]\n\t" \
    "adoxq %[hi], %[a4]\n\t" "adoxq %[top], %[top]"
#define REG_S_OPERANDS [s0] "r"(s[0]), [s1] "r"(s[1]), [s2] "r"(s[2]), [s3] "r"(s[3])
// clang-format on

/// The product rows of Row<4> for s[] in registers.
struct RegRow4
{
    /// Sets a[0..4] = s[]⋅y.
    template <size_t K>
    [[gnu::always_inline]] static void set(
        std::array<uint64_t, K>& a, const std::array<uint64_t, 4>& s, uint64_t y) noexcept
    {
        static constexpr size_t P = 0;
        uint64_t lo = 0;
        asm(SET_ROW_REG : ROW_OPERANDS4("=&r"), [lo] "=&r"(lo) : REG_S_OPERANDS, "d"(y) : "cc");
    }
    /// Adds s[]⋅y to a[P..P+4], the carry goes to a[P+5].
    template <size_t P, size_t K>
    [[gnu::always_inline]] static void add_new(
        std::array<uint64_t, K>& a, const std::array<uint64_t, 4>& s, uint64_t y) noexcept
    {
        uint64_t lo = 0;
        uint64_t hi = 0;
        asm(ADD_ROW_REG
            : ROW_OPERANDS4("+r"), [top] "=&r"(a[P + 5]), [lo] "=&r"(lo), [hi] "=&r"(hi)
            : REG_S_OPERANDS, "d"(y)
            : "cc");
    }
};

#undef REG_S_OPERANDS
#undef ADD_ROW_REG
#undef SET_ROW_REG
#undef MULX_ADD_REG
// NOLINTEND(hicpp-no-assembler,misc-const-correctness)
#undef DEFINE_ROW
#undef T_OPERANDS4
#undef T_OPERANDS3
#undef T_OPERANDS2
#undef T_OPERANDS1
#undef ADD_T4
#undef ADD_T3
#undef ADD_T2
#undef ADD_T1
#undef ROW_OPERANDS4
#undef ROW_OPERANDS3
#undef ROW_OPERANDS2
#undef ROW_OPERANDS1
#undef SET_ROW4
#undef SET_ROW3
#undef SET_ROW2
#undef SET_ROW1
#undef MULX_ADD_ROW4
#undef MULX_ADD_ROW3
#undef MULX_ADD_ROW2
#undef MULX_ADD_ROW1
#undef MULX_ADD_LAST
#undef MULX_ADD
#else
// The aarch64 rows compute the low halves of the products, add them in a carry chain, then compute
// the high halves into the same registers and add them in another chain one word up.

// NOLINTBEGIN(hicpp-no-assembler,misc-const-correctness)
// clang-format off
#define LO(i) "mul %[t" #i "], %[s" #i "], %[y]\n\t"
#define HI(i) "umulh %[t" #i "], %[s" #i "], %[y]\n\t"
#define LOS1 LO(0)
#define LOS2 LOS1 LO(1)
#define LOS3 LOS2 LO(2)
#define LOS4 LOS3 LO(3)
// Without the low half of s[0]⋅y, which cancels a[0].
#define LOSC1
#define LOSC2 LO(1)
#define LOSC3 LO(1) LO(2)
#define LOSC4 LO(1) LO(2) LO(3)
#define HIS1 HI(0)
#define HIS2 HIS1 HI(1)
#define HIS3 HIS2 HI(2)
#define HIS4 HIS3 HI(3)

#define ADD_LO0 "adds %[a0], %[a0], %[t0]\n\t"
// The carry of a[0] + lo(s[0]⋅y) = 0 (mod 2⁶⁴) is a[0] ≠ 0.
#define CANCEL_LO0 "subs xzr, %[a0], #1\n\t"
// The low halves; MUL and UMULH keep the flags, so the carry waits for the high half of the last
// product, which cannot overflow.
#define LO_PASS1(op0) op0
#define LO_PASS2(op0) op0 "adcs %[a1], %[a1], %[t1]\n\t"
#define LO_PASS3(op0) op0 "adcs %[a1], %[a1], %[t1]\n\t" "adcs %[a2], %[a2], %[t2]\n\t"
#define LO_PASS4(op0) op0 "adcs %[a1], %[a1], %[t1]\n\t" "adcs %[a2], %[a2], %[t2]\n\t" \
    "adcs %[a3], %[a3], %[t3]\n\t"
#define ABSORB(i) "adc %[t" #i "], %[t" #i "], xzr\n\t"
// The high halves, one word up; the carry goes to the top word.
#define HI_PASS1 ABSORB(0) "adds %[a1], %[a1], %[t0]\n\t"
#define HI_PASS2 ABSORB(1) "adds %[a1], %[a1], %[t0]\n\t" "adcs %[a2], %[a2], %[t1]\n\t"
#define HI_PASS3 ABSORB(2) "adds %[a1], %[a1], %[t0]\n\t" "adcs %[a2], %[a2], %[t1]\n\t" \
    "adcs %[a3], %[a3], %[t2]\n\t"
#define HI_PASS4 ABSORB(3) "adds %[a1], %[a1], %[t0]\n\t" "adcs %[a2], %[a2], %[t1]\n\t" \
    "adcs %[a3], %[a3], %[t2]\n\t" "adcs %[a4], %[a4], %[t3]\n\t"
#define TOP_NEW "adc %[top], xzr, xzr"
#define TOP_ADD "adc %[top], %[top], xzr"

#define HI2(i) "umulh %[u" #i "], %[s" #i "], %[y]\n\t"
#define SET1 "mul %[a0], %[s0], %[y]\n\t" "umulh %[a1], %[s0], %[y]"
#define SET2 "mul %[a0], %[s0], %[y]\n\t" "umulh %[t0], %[s0], %[y]\n\t" LO(1) HI2(1) \
    "adds %[a1], %[t1], %[t0]\n\t" "adc %[a2], %[u1], xzr"
#define SET3 "mul %[a0], %[s0], %[y]\n\t" "umulh %[t0], %[s0], %[y]\n\t" LO(1) HI2(1) LO(2) HI2(2) \
    "adds %[a1], %[t1], %[t0]\n\t" "adcs %[a2], %[t2], %[u1]\n\t" "adc %[a3], %[u2], xzr"
#define SET4 "mul %[a0], %[s0], %[y]\n\t" "umulh %[t0], %[s0], %[y]\n\t" LO(1) HI2(1) LO(2) HI2(2) \
    LO(3) HI2(3) "adds %[a1], %[t1], %[t0]\n\t" "adcs %[a2], %[t2], %[u1]\n\t" \
    "adcs %[a3], %[t3], %[u2]\n\t" "adc %[a4], %[u3], xzr"

#define ROW_OPERANDS1(c) [a0] c(a[P]), [a1] c(a[P + 1])
#define ROW_OPERANDS2(c) ROW_OPERANDS1(c), [a2] c(a[P + 2])
#define ROW_OPERANDS3(c) ROW_OPERANDS2(c), [a3] c(a[P + 3])
#define ROW_OPERANDS4(c) ROW_OPERANDS3(c), [a4] c(a[P + 4])
// Without a0, which the cancelling rows only read.
#define ROWC_OPERANDS1(c) [a1] c(a[P + 1])
#define ROWC_OPERANDS2(c) ROWC_OPERANDS1(c), [a2] c(a[P + 2])
#define ROWC_OPERANDS3(c) ROWC_OPERANDS2(c), [a3] c(a[P + 3])
#define ROWC_OPERANDS4(c) ROWC_OPERANDS3(c), [a4] c(a[P + 4])
#define S_OPERANDS1 [s0] "r"(s[0])
#define S_OPERANDS2 S_OPERANDS1, [s1] "r"(s[1])
#define S_OPERANDS3 S_OPERANDS2, [s2] "r"(s[2])
#define S_OPERANDS4 S_OPERANDS3, [s3] "r"(s[3])
#define TMP_OPERANDS1 [t0] "=&r"(t[0])
#define TMP_OPERANDS2 TMP_OPERANDS1, [t1] "=&r"(t[1])
#define TMP_OPERANDS3 TMP_OPERANDS2, [t2] "=&r"(t[2])
#define TMP_OPERANDS4 TMP_OPERANDS3, [t3] "=&r"(t[3])
#define SET_TMP_OPERANDS1
#define SET_TMP_OPERANDS2 , [t0] "=&r"(t[0]), [t1] "=&r"(t[1]), [u1] "=&r"(h[1])
#define SET_TMP_OPERANDS3 SET_TMP_OPERANDS2, [t2] "=&r"(t[2]), [u2] "=&r"(h[2])
#define SET_TMP_OPERANDS4 SET_TMP_OPERANDS3, [t3] "=&r"(t[3]), [u3] "=&r"(h[3])

#define ADD_T1(top) "adds %[a0], %[a0], %[u0]\n\t" "adcs %[a1], %[a1], " top "\n\t" \
    "adcs %[a2], %[a2], xzr\n\t" "adcs %[a3], %[a3], xzr\n\t" "adc %[a4], %[a4], xzr"
#define ADD_T2(top) "adds %[a0], %[a0], %[u0]\n\t" "adcs %[a1], %[a1], %[u1]\n\t" \
    "adcs %[a2], %[a2], " top "\n\t" "adcs %[a3], %[a3], xzr\n\t" "adc %[a4], %[a4], xzr"
#define ADD_T3(top) "adds %[a0], %[a0], %[u0]\n\t" "adcs %[a1], %[a1], %[u1]\n\t" \
    "adcs %[a2], %[a2], %[u2]\n\t" "adcs %[a3], %[a3], " top "\n\t" "adc %[a4], %[a4], xzr"
#define ADD_T4(top) "adds %[a0], %[a0], %[u0]\n\t" "adcs %[a1], %[a1], %[u1]\n\t" \
    "adcs %[a2], %[a2], %[u2]\n\t" "adcs %[a3], %[a3], %[u3]\n\t" "adc %[a4], %[a4], " top
#define T_OPERANDS1 [u0] "r"(t[0])
#define T_OPERANDS2 T_OPERANDS1, [u1] "r"(t[1])
#define T_OPERANDS3 T_OPERANDS2, [u2] "r"(t[2])
#define T_OPERANDS4 T_OPERANDS3, [u3] "r"(t[3])
// clang-format on

template <size_t W>
struct Row;

#define DEFINE_ROW(W)                                                                              \
    template <>                                                                                    \
    struct Row<W>                                                                                  \
    {                                                                                              \
        /** Sets a[P..P+W] = s[]⋅y. */                                                             \
        template <size_t P, size_t K>                                                              \
        [[gnu::always_inline]] static void set(                                                    \
            std::array<uint64_t, K>& a, const uint64_t* s, uint64_t y) noexcept                    \
        {                                                                                          \
            [[maybe_unused]] std::array<uint64_t, W> t;                                            \
            [[maybe_unused]] std::array<uint64_t, W> h;                                            \
            asm(SET##W                                                                             \
                : ROW_OPERANDS##W("=&r") SET_TMP_OPERANDS##W                                       \
                : S_OPERANDS##W, [y] "r"(y)                                                        \
                : "cc");                                                                           \
        }                                                                                          \
        /** Adds s[]⋅y to a[P..P+W], the carry goes to a[P+W+1]. */                                \
        template <size_t P, size_t K>                                                              \
        [[gnu::always_inline]] static void add_new(                                                \
            std::array<uint64_t, K>& a, const uint64_t* s, uint64_t y) noexcept                    \
        {                                                                                          \
            std::array<uint64_t, W> t;                                                             \
            asm(LOS##W LO_PASS##W(ADD_LO0) HIS##W HI_PASS##W TOP_NEW                               \
                : ROW_OPERANDS##W("+r"), [top] "=&r"(a[P + (W) + 1]), TMP_OPERANDS##W              \
                : S_OPERANDS##W, [y] "r"(y)                                                        \
                : "cc");                                                                           \
        }                                                                                          \
        /** Adds s[]⋅y to a[P..P+W+1] where y makes a[P] 0; a[P] is not updated. */                \
        template <size_t P, size_t K>                                                              \
        [[gnu::always_inline]] static void add_cancel(                                             \
            std::array<uint64_t, K>& a, const uint64_t* s, uint64_t y) noexcept                    \
        {                                                                                          \
            std::array<uint64_t, W> t;                                                             \
            asm(LOSC##W LO_PASS##W(CANCEL_LO0) HIS##W HI_PASS##W TOP_ADD                           \
                : ROWC_OPERANDS##W("+r"), [top] "+r"(a[P + (W) + 1]), TMP_OPERANDS##W              \
                : [a0] "r"(a[P]), S_OPERANDS##W, [y] "r"(y)                                        \
                : "cc");                                                                           \
        }                                                                                          \
        /** Adds s[]⋅y to a[P..P+W] where y makes a[P] 0, the carry goes to a[P+W+1]. */           \
        template <size_t P, size_t K>                                                              \
        [[gnu::always_inline]] static void add_cancel_new(                                         \
            std::array<uint64_t, K>& a, const uint64_t* s, uint64_t y) noexcept                    \
        {                                                                                          \
            std::array<uint64_t, W> t;                                                             \
            asm(LOSC##W LO_PASS##W(CANCEL_LO0) HIS##W HI_PASS##W TOP_NEW                           \
                : ROWC_OPERANDS##W("+r"), [top] "=&r"(a[P + (W) + 1]), TMP_OPERANDS##W             \
                : [a0] "r"(a[P]), S_OPERANDS##W, [y] "r"(y)                                        \
                : "cc");                                                                           \
        }                                                                                          \
        /** Adds s[]⋅y to a[P..P+W+1]. */                                                          \
        template <size_t P, size_t K>                                                              \
        [[gnu::always_inline]] static void add(                                                    \
            std::array<uint64_t, K>& a, const uint64_t* s, uint64_t y) noexcept                    \
        {                                                                                          \
            std::array<uint64_t, W> t;                                                             \
            asm(LOS##W LO_PASS##W(ADD_LO0) HIS##W HI_PASS##W TOP_ADD                               \
                : ROW_OPERANDS##W("+r"), [top] "+r"(a[P + (W) + 1]), TMP_OPERANDS##W               \
                : S_OPERANDS##W, [y] "r"(y)                                                        \
                : "cc");                                                                           \
        }                                                                                          \
        /** Adds t[0..W-1] to a[0..4]. */                                                          \
        template <size_t K>                                                                        \
        [[gnu::always_inline]] static void add_t(                                                  \
            std::array<uint64_t, K>& a, const uint64_t* t) noexcept                                \
        {                                                                                          \
            static constexpr size_t P = 0;                                                         \
            asm(ADD_T##W("xzr") : ROW_OPERANDS4("+&r") : T_OPERANDS##W : "cc");                    \
        }                                                                                          \
        /** Adds t[0..W-1] and top⋅2^(64W) to a[0..4]. */                                          \
        template <size_t K>                                                                        \
        [[gnu::always_inline]] static void add_t_top(                                              \
            std::array<uint64_t, K>& a, const uint64_t* t, uint64_t top) noexcept                  \
        {                                                                                          \
            static constexpr size_t P = 0;                                                         \
            asm(ADD_T##W("%[top]") : ROW_OPERANDS4("+&r") : T_OPERANDS##W, [top] "r"(top) : "cc"); \
        }                                                                                          \
    };

DEFINE_ROW(1)
DEFINE_ROW(2)
DEFINE_ROW(3)
DEFINE_ROW(4)

template <size_t W, size_t K, size_t H>
[[gnu::always_inline]] inline void add_high(
    std::array<uint64_t, K>& a, const std::array<uint64_t, H>& h) noexcept
{
    static constexpr size_t P = W + 1;
    if constexpr (W == 1)
    {
        asm("adds %[a0], %[a0], %[h0]\n\tadcs %[a1], %[a1], %[h1]\n\t"
            "adcs %[a2], %[a2], %[h2]\n\tadc %[a3], %[a3], xzr"
            : ROW_OPERANDS3("+&r")
            : [h0] "r"(h[0]), [h1] "r"(h[1]), [h2] "r"(h[2])
            : "cc");
    }
    else if constexpr (W == 2)
    {
        asm("adds %[a0], %[a0], %[h0]\n\tadcs %[a1], %[a1], %[h1]\n\t"
            "adcs %[a2], %[a2], xzr\n\tadc %[a3], %[a3], xzr"
            : ROW_OPERANDS3("+&r")
            : [h0] "r"(h[0]), [h1] "r"(h[1])
            : "cc");
    }
    else
    {
        asm("adds %[a0], %[a0], %[h0]\n\tadcs %[a1], %[a1], xzr\n\t"
            "adcs %[a2], %[a2], xzr\n\tadc %[a3], %[a3], xzr"
            : ROW_OPERANDS3("+&r")
            : [h0] "r"(h[0])
            : "cc");
    }
}

// NOLINTEND(hicpp-no-assembler,misc-const-correctness)
#undef DEFINE_ROW
#undef T_OPERANDS4
#undef T_OPERANDS3
#undef T_OPERANDS2
#undef T_OPERANDS1
#undef ADD_T4
#undef ADD_T3
#undef ADD_T2
#undef ADD_T1
#undef SET_TMP_OPERANDS4
#undef SET_TMP_OPERANDS3
#undef SET_TMP_OPERANDS2
#undef SET_TMP_OPERANDS1
#undef TMP_OPERANDS4
#undef TMP_OPERANDS3
#undef TMP_OPERANDS2
#undef TMP_OPERANDS1
#undef S_OPERANDS4
#undef S_OPERANDS3
#undef S_OPERANDS2
#undef S_OPERANDS1
#undef ROW_OPERANDS4
#undef ROW_OPERANDS3
#undef ROW_OPERANDS2
#undef ROW_OPERANDS1
#undef ROWC_OPERANDS4
#undef ROWC_OPERANDS3
#undef ROWC_OPERANDS2
#undef ROWC_OPERANDS1
#undef HI2
#undef SET4
#undef SET3
#undef SET2
#undef SET1
#undef TOP_ADD
#undef TOP_NEW
#undef HI_PASS4
#undef HI_PASS3
#undef HI_PASS2
#undef HI_PASS1
#undef ABSORB
#undef LO_PASS4
#undef LO_PASS3
#undef LO_PASS2
#undef LO_PASS1
#undef CANCEL_LO0
#undef ADD_LO0
#undef HIS4
#undef HIS3
#undef HIS2
#undef HIS1
#undef LOSC4
#undef LOSC3
#undef LOSC2
#undef LOSC1
#undef LOS4
#undef LOS3
#undef LOS2
#undef LOS1
#undef HI
#undef LO
#endif

// The copies between the windows and the memory spell out the word indices: a loop over a
// std::array keeps GCC from holding its words in registers.

/// Copies s[S..S+C-1] to d[D..D+C-1].
template <size_t D, size_t S, typename Dst, typename Src, size_t... I>
[[gnu::always_inline]] inline void copy_words(
    Dst& d, const Src& s, std::index_sequence<I...>) noexcept
{
    ((d[D + I] = s[S + I]), ...);
}

template <size_t D, size_t S, size_t C, typename Dst, typename Src>
[[gnu::always_inline]] inline void copy_words(Dst& d, const Src& s) noexcept
{
    copy_words<D, S>(d, s, std::make_index_sequence<C>{});
}

/// Subtracts m[0..N-1] from a[0..N-1].
template <size_t K, size_t... I>
[[gnu::always_inline]] inline void sub_words(
    std::array<uint64_t, K>& a, const uint64_t* m, std::index_sequence<I...>) noexcept
{
    bool borrow = false;
    ((std::tie(a[I], borrow) = intx::subc(a[I], m[I], borrow)), ...);
}

/// Row r of the lowest chunk: computes q[r] and adds q[r]⋅m[], which makes a[r] 0.
/// Without ADD_T the window is still empty at row 0. Without PRODUCT the rows only reduce: x and y
/// are not used.
template <size_t W, bool ADD_T, bool PRODUCT, size_t r, size_t K, size_t R>
[[gnu::always_inline]] inline void low_chunk_row(std::array<uint64_t, K>& a,
    std::array<uint64_t, R>& q, const uint64_t* x, const uint64_t* y, const uint64_t* m,
    uint64_t m_inv) noexcept
{
    static constexpr bool EMPTY = r == 0 && !ADD_T;
    if constexpr (PRODUCT)
    {
        if constexpr (EMPTY)
            Row<W>::template set<0>(a, x, y[0]);
        else
            Row<W>::template add_new<r>(a, x, y[r]);
    }
    q[r] = a[r] * m_inv;
    if constexpr (EMPTY || !PRODUCT)
        Row<W>::template add_cancel_new<r>(a, m, q[r]);
    else
        Row<W>::template add_cancel<r>(a, m, q[r]);
}

template <size_t W, bool ADD_T, bool PRODUCT, size_t K, size_t R, size_t... I>
[[gnu::always_inline]] inline void low_chunk_rows(std::array<uint64_t, K>& a,
    std::array<uint64_t, R>& q, const uint64_t* x, const uint64_t* y, const uint64_t* m,
    uint64_t m_inv, std::index_sequence<I...>) noexcept
{
    (low_chunk_row<W, ADD_T, PRODUCT, I>(a, q, x, y, m, m_inv), ...);
}

/// The lowest chunk of a block of R rows, of W ≥ R words: computes q[] and the carry c[] into
/// the next chunk. With ADD_T it starts from the accumulator words t[0..W-1], which it shifts by
/// R words.
template <size_t W, size_t R, bool ADD_T, bool PRODUCT = true>
[[gnu::always_inline]] inline void low_chunk(std::array<uint64_t, R + 1>& c,
    std::array<uint64_t, R>& q, uint64_t* t, const uint64_t* x, const uint64_t* y,
    const uint64_t* m, uint64_t m_inv) noexcept
{
    static_assert(W >= R);
    std::array<uint64_t, W + R + 1> a;  // NOLINT(*-member-init): the rows set the words.
    if constexpr (ADD_T)
    {
        copy_words<0, 0, W>(a, t);
        a[W] = 0;
    }
    low_chunk_rows<W, ADD_T, PRODUCT>(a, q, x, y, m, m_inv, std::make_index_sequence<R>{});
    copy_words<0, R, W - R>(t, a);
    copy_words<0, W, R + 1>(c, a);
}

/// Row r of a chunk above the lowest: the word a[r] is then done.
template <size_t W, bool PRODUCT, size_t r, size_t K, size_t R>
[[gnu::always_inline]] inline void chunk_row(std::array<uint64_t, K>& a, uint64_t* out,
    const uint64_t* x, const uint64_t* y, const uint64_t* m,
    const std::array<uint64_t, R>& q) noexcept
{
    if constexpr (PRODUCT)
    {
        Row<W>::template add_new<r>(a, x, y[r]);
        Row<W>::template add<r>(a, m, q[r]);
    }
    else
        Row<W>::template add_new<r>(a, m, q[r]);
    if constexpr (r <= W)
        out[r] = a[r];
}

template <size_t W, bool PRODUCT, size_t K, size_t R, size_t... I>
[[gnu::always_inline]] inline void chunk_rows(std::array<uint64_t, K>& a, uint64_t* out,
    const uint64_t* x, const uint64_t* y, const uint64_t* m, const std::array<uint64_t, R>& q,
    std::index_sequence<I...>) noexcept
{
    (chunk_row<W, PRODUCT, I>(a, out, x, y, m, q), ...);
}

/// A chunk of W words of a block of R rows, with the carry c[] from the chunk below.
/// With ADD_T it adds the accumulator words t[0..W-1]. It stores the words that are done to out[]
/// and the carry into the next chunk to c[], but the last chunk stores all the words of the
/// accumulator except its top word, which it adds before and replaces after.
/// Without PRODUCT the rows only add q[]⋅m[]: x and y are not used.
template <size_t W, size_t R, bool ADD_T, bool LAST, bool PRODUCT = true>
[[gnu::always_inline]] inline void chunk(std::array<uint64_t, R + 1>& c, const uint64_t* t,
    uint64_t* out, const uint64_t* x, const uint64_t* y, const uint64_t* m,
    const std::array<uint64_t, R>& q, uint64_t& top) noexcept
{
#ifdef __aarch64__
    // The AArch64 rows take the words in registers: load them once, as the stores to out may alias.
    std::array<uint64_t, W> xw;  // NOLINT(*-member-init): copied below.
    std::array<uint64_t, W> mw;  // NOLINT(*-member-init): copied below.
    if constexpr (PRODUCT)
    {
        copy_words<0, 0, W>(xw, x);
        x = xw.data();
    }
    copy_words<0, 0, W>(mw, m);
    m = mw.data();
#endif
    // The addition of t[] works on a[0..4].
    static constexpr size_t K = std::max<size_t>(W + R + 1, ADD_T ? 5 : 0);
    static constexpr size_t ZERO_TO = std::max<size_t>(W, ADD_T ? 4 : 0);
    std::array<uint64_t, K> a;  // NOLINT(*-member-init): the rows set the words.
    copy_words<0, 0, R + 1>(a, c);
    if constexpr (ZERO_TO > R)
        copy_words<R + 1, 0, ZERO_TO - R>(a, std::array<uint64_t, ZERO_TO - R>{});
    if constexpr (ADD_T)
    {
        static_assert(R == 4 || !PRODUCT);
        if constexpr (LAST)
            Row<W>::add_t_top(a, t, top);
        else
            Row<W>::add_t(a, t);
    }

    // For W < R the carry words above the chunk would be the top words of the first rows,
    // which take only a carry. Leave them out and add them after the rows.
    if constexpr (W < R)
    {
        static_assert(LAST);
        std::array<uint64_t, R - W> h{};
        copy_words<0, W + 1, R - W>(h, a);
        chunk_rows<W, PRODUCT>(a, out, x, y, m, q, std::make_index_sequence<R>{});
        add_high<W>(a, h);
    }
    else
        chunk_rows<W, PRODUCT>(a, out, x, y, m, q, std::make_index_sequence<R>{});
    if constexpr (W + 1 < R)
        copy_words<W + 1, W + 1, R - W - 1>(out, a);
    if constexpr (LAST)
    {
        copy_words<R, R, W>(out, a);
        top = a[W + R];
    }
    else
    {
        copy_words<R, R, W - R>(out, a);
        copy_words<0, W, R + 1>(c, a);
    }
}

/// A block of R rows for n = 4⋅k + S words, which shifts the accumulator t[] by R words.
/// Without PRODUCT the rows only reduce: x and y are not used.
template <size_t R, bool ADD_T, size_t S, bool PRODUCT = true>
[[gnu::always_inline]] inline void block(uint64_t* t, const uint64_t* x, const uint64_t* y,
    const uint64_t* m, uint64_t m_inv, size_t k, uint64_t& top) noexcept
{
#ifdef __aarch64__
    std::array<uint64_t, R> yw;  // NOLINT(*-member-init): copied below.
    if constexpr (PRODUCT)
    {
        copy_words<0, 0, R>(yw, y);
        y = yw.data();
    }
#endif
    std::array<uint64_t, R + 1> c;  // NOLINT(*-member-init): set by low_chunk().
    std::array<uint64_t, R> q;      // NOLINT(*-member-init): set by low_chunk().
    low_chunk<4, R, ADD_T, PRODUCT>(c, q, t, x, y, m, m_inv);
    static constexpr size_t LAST_W = S == 0 ? 4 : S;
    const auto last = S == 0 ? k - 1 : k;
    for (size_t j = 1; j < last; ++j)
        chunk<4, R, ADD_T, false, PRODUCT>(
            c, t + 4 * j, t + 4 * j - R, x + 4 * j, y, m + 4 * j, q, top);
    chunk<LAST_W, R, ADD_T, true, PRODUCT>(
        c, t + 4 * last, t + 4 * last - R, x + 4 * last, y, m + 4 * last, q, top);
}

/// The almost Montgomery multiplication for n = 4⋅k + S > 4 words.
template <size_t S>
[[gnu::noinline]] void mul_amm_blocks(uint64_t* r, const uint64_t* x, const uint64_t* y,
    const uint64_t* m, uint64_t m_inv, size_t n) noexcept
{
    static constexpr size_t FIRST_R = S == 0 ? 4 : S;
    const auto k = n / 4;
    uint64_t top = 0;
    block<FIRST_R, false, S>(r, x, y, m, m_inv, k, top);
    for (size_t i = FIRST_R; i < n; i += 4)
        block<4, true, S>(r, x, y + i, m, m_inv, k, top);
    if (top != 0) [[unlikely]]
        sub({r, n}, {m, n});
}

/// The Montgomery reduction for n = 4⋅k + S > 4 words: the blocks of the almost Montgomery
/// multiplication without the products. The accumulator is t[] and its top word, which is 0 at the
/// end, as the result is at most m.
template <size_t S>
[[gnu::noinline]] void redc_blocks(
    uint64_t* t, const uint64_t* m, uint64_t m_inv, size_t n) noexcept
{
    static constexpr size_t FIRST_R = S == 0 ? 4 : S;
    const auto k = n / 4;
    uint64_t top = 0;
    // The products are not used: x and y are not read.
    block<FIRST_R, true, S, false>(t, m, m, m, m_inv, k, top);
    for (size_t i = FIRST_R; i < n; i += 4)
        block<4, true, S, false>(t, m, m, m, m_inv, k, top);
    assert(top == 0);
}

/// The almost Montgomery multiplication for N ≤ 4 words.
template <size_t N>
[[gnu::always_inline]] inline void mul_amm_small(
    uint64_t* r, const uint64_t* x, const uint64_t* y, const uint64_t* m, uint64_t m_inv) noexcept
{
    std::array<uint64_t, N + 1> c;  // NOLINT(*-member-init): set by low_chunk().
    std::array<uint64_t, N> q;      // NOLINT(*-member-init): set by low_chunk().
    low_chunk<N, N, false>(c, q, r, x, y, m, m_inv);
    if (c[N] != 0) [[unlikely]]
        sub_words(c, m, std::make_index_sequence<N>{});
    copy_words<0, 0, N>(r, c);
}

/// The Montgomery reduction for N ≤ 4 words.
template <size_t N>
[[gnu::always_inline]] inline void redc_small(
    uint64_t* t, const uint64_t* m, uint64_t m_inv) noexcept
{
    std::array<uint64_t, N + 1> c;  // NOLINT(*-member-init): set by low_chunk().
    std::array<uint64_t, N> q;      // NOLINT(*-member-init): set by low_chunk().
    low_chunk<N, N, true, false>(c, q, t, m, m, m, m_inv);
    assert(c[N] == 0);
    copy_words<0, 0, N>(t, c);
}

}  // namespace

EVMONE_PRESERVE_NONE void mul_amm_asm(uint64_t* r, const uint64_t* x, const uint64_t* y,
    const uint64_t* mod, uint64_t mod_inv, size_t n) noexcept
{
    assert(mod[0] * mod_inv == ~uint64_t{0});
    assert(mod[n - 1] != 0);
    assert(r != x && r != y && r != mod);
    if (n == 4) [[likely]]
    {
        mul_amm_small<4>(r, x, y, mod, mod_inv);
        return;
    }
    switch (n)
    {
    case 1:
        mul_amm_small<1>(r, x, y, mod, mod_inv);
        return;
    case 2:
        mul_amm_small<2>(r, x, y, mod, mod_inv);
        return;
    case 3:
        mul_amm_small<3>(r, x, y, mod, mod_inv);
        return;
    default:
        break;
    }
    switch (n % 4)
    {
    case 0:
        mul_amm_blocks<0>(r, x, y, mod, mod_inv, n);
        break;
    case 1:
        mul_amm_blocks<1>(r, x, y, mod, mod_inv, n);
        break;
    case 2:
        mul_amm_blocks<2>(r, x, y, mod, mod_inv, n);
        break;
    default:
        mul_amm_blocks<3>(r, x, y, mod, mod_inv, n);
        break;
    }
}

EVMONE_PRESERVE_NONE void redc_asm(
    uint64_t* t, const uint64_t* mod, uint64_t mod_inv, size_t n) noexcept
{
    assert(mod[0] * mod_inv == ~uint64_t{0});
    assert(mod[n - 1] != 0);
    switch (n)
    {
    case 1:
        redc_small<1>(t, mod, mod_inv);
        return;
    case 2:
        redc_small<2>(t, mod, mod_inv);
        return;
    case 3:
        redc_small<3>(t, mod, mod_inv);
        return;
    case 4:
        redc_small<4>(t, mod, mod_inv);
        return;
    default:
        break;
    }
    switch (n % 4)
    {
    case 0:
        redc_blocks<0>(t, mod, mod_inv, n);
        break;
    case 1:
        redc_blocks<1>(t, mod, mod_inv, n);
        break;
    case 2:
        redc_blocks<2>(t, mod, mod_inv, n);
        break;
    default:
        redc_blocks<3>(t, mod, mod_inv, n);
        break;
    }
}

EVMONE_PRESERVE_NONE void sqr_n_amm_256_asm(
    uint64_t* r, const uint64_t* x, size_t k, const uint64_t* mod, uint64_t mod_inv) noexcept
{
    assert(mod[0] * mod_inv == ~uint64_t{0});
    assert(mod[3] != 0);
    // The value stays in registers between the squarings.
    std::array<uint64_t, 4> v;  // NOLINT(*-member-init): copied below.
    copy_words<0, 0, 4>(v, x);
#ifdef __aarch64__
    std::array<uint64_t, 4> mw;  // NOLINT(*-member-init): copied below.
    copy_words<0, 0, 4>(mw, mod);
    mod = mw.data();
#endif
    for (; k != 0; --k)
    {
        std::array<uint64_t, 5> c;  // NOLINT(*-member-init): set below.
#ifdef __x86_64__
        std::array<uint64_t, 9> a;  // NOLINT(*-member-init): the rows set the words.
        RegRow4::set(a, v, v[0]);
        Row<4>::add_cancel_new<0>(a, mod, a[0] * mod_inv);
        RegRow4::add_new<1>(a, v, v[1]);
        Row<4>::add_cancel<1>(a, mod, a[1] * mod_inv);
        RegRow4::add_new<2>(a, v, v[2]);
        Row<4>::add_cancel<2>(a, mod, a[2] * mod_inv);
        RegRow4::add_new<3>(a, v, v[3]);
        Row<4>::add_cancel<3>(a, mod, a[3] * mod_inv);
        copy_words<0, 4, 5>(c, a);
#else
        std::array<uint64_t, 4> q;  // NOLINT(*-member-init): set by low_chunk().
        low_chunk<4, 4, false>(c, q, nullptr, v.data(), v.data(), mod, mod_inv);
#endif
        if (c[4] != 0) [[unlikely]]
            sub_words(c, mod, std::make_index_sequence<4>{});
        copy_words<0, 0, 4>(v, c);
    }
    copy_words<0, 0, 4>(r, v);
}

#ifdef __x86_64__
// NOLINTBEGIN(hicpp-no-assembler,misc-const-correctness)
// clang-format off

// One word of x[] += y[]⋅m + c with m in rdx: the low half of the product and the high half of
// the previous one are added on OF, then the word of x on CF.
#define ADDMUL_WORD(off, lo, hi, prev)                  \
    "mulxq " #off "(%[y]), %[" #lo "], %[" #hi "]\n\t"  \
    "adoxq %[" #prev "], %[" #lo "]\n\t"                \
    "adcxq " #off "(%[x]), %[" #lo "]\n\t"              \
    "movq %[" #lo "], " #off "(%[x])\n\t"

// The groups of 4 words with the counter in rcx, ending with the pending carries added to c.
// JRCXZ and LEA keep the flags. The last product's high half goes to c, the first word reads it.
#define ADDMUL_GROUPS                                                       \
    "1:\n\t"                                                                \
    "jrcxz 2f\n\t"                                                          \
    ADDMUL_WORD(0, lo0, hi0, c) ADDMUL_WORD(8, lo1, hi1, hi0)               \
    ADDMUL_WORD(16, lo0, hi0, hi1) ADDMUL_WORD(24, lo1, c, hi0)             \
    "leaq 32(%[x]), %[x]\n\t"                                               \
    "leaq 32(%[y]), %[y]\n\t"                                               \
    "leaq -1(%[g]), %[g]\n\t"                                               \
    "jmp 1b\n\t"                                                            \
    "2:\n\t"                                                                \
    "movl $0, %k[lo0]\n\t"                                                  \
    "adoxq %[lo0], %[c]\n\t"                                                \
    "adcq %[lo0], %[c]\n\t"

// The words before the groups: advance x and y by W words, the last high half goes to c.
#define ADDMUL_SKIP(W, hi)                                                  \
    "movq %[" #hi "], %[c]\n\t"                                             \
    "leaq " #W "*8(%[x]), %[x]\n\t"                                         \
    "leaq " #W "*8(%[y]), %[y]\n\t"

#define ADDMUL_OPERANDS                                                     \
    : [c] "+&r"(c), [x] "+&r"(x), [y] "+&r"(y), [g] "+&c"(g), [lo0] "=&r"(lo0), \
      [lo1] "=&r"(lo1), [hi0] "=&r"(hi0), [hi1] "=&r"(hi1)                  \
    : "d"(m)                                                                \
    : "cc", "memory"

// clang-format on

uint64_t addmul_asm(uint64_t* x, const uint64_t* y, size_t n, uint64_t m, uint64_t c) noexcept
{
    // The pair of carry chains runs through the whole row: the high half of a product is added
    // to the low half of the next on OF, the word of x on CF. The words not in a group of 4 go
    // first, then the groups in a loop. The last high half absorbs the carries: the sum is the
    // carry word of the addmul, which fits.
    // The outputs are early-clobber: c may have the value of m and the same register.
    size_t g = n / 4;
    uint64_t lo0 = 0;
    uint64_t lo1 = 0;
    uint64_t hi0 = 0;
    uint64_t hi1 = 0;
    switch (n % 4)
    {
    case 0:
        asm("xorl %k[lo0], %k[lo0]\n\t" ADDMUL_GROUPS ADDMUL_OPERANDS);
        break;
    case 1:
        asm("xorl %k[lo0], %k[lo0]\n\t" ADDMUL_WORD(0, lo0, hi0, c) ADDMUL_SKIP(1, hi0)
                ADDMUL_GROUPS ADDMUL_OPERANDS);
        break;
    case 2:
        asm("xorl %k[lo0], %k[lo0]\n\t" ADDMUL_WORD(0, lo0, hi0, c) ADDMUL_WORD(8, lo1, hi1, hi0)
                ADDMUL_SKIP(2, hi1) ADDMUL_GROUPS ADDMUL_OPERANDS);
        break;
    default:
        asm("xorl %k[lo0], %k[lo0]\n\t" ADDMUL_WORD(0, lo0, hi0, c) ADDMUL_WORD(8, lo1, hi1, hi0)
                ADDMUL_WORD(16, lo0, hi0, hi1) ADDMUL_SKIP(3, hi0) ADDMUL_GROUPS ADDMUL_OPERANDS);
        break;
    }
    return c;
}

#undef ADDMUL_WORD
#undef ADDMUL_GROUPS
#undef ADDMUL_SKIP
#undef ADDMUL_OPERANDS
// NOLINTEND(hicpp-no-assembler,misc-const-correctness)

EVMONE_PRESERVE_NONE intx::uint256 mul_mont_256_generic(
    const intx::uint256& x, const intx::uint256& y, const intx::uint256& m, uint64_t m_inv) noexcept
{
    return mul_mont_generic(x, y, m, m_inv);
}

EVMONE_PRESERVE_NONE intx::uint256 sqr_mont_256_generic(
    const intx::uint256& x, const intx::uint256& m, uint64_t m_inv) noexcept
{
    return mul_mont_generic(x, x, m, m_inv);
}

#if defined(__BMI2__) && defined(__ADX__)
constinit decltype(&mul_mont_256_generic) mul_mont_256 = mul_mont_256_adx;
constinit decltype(&mul_mont_256_generic) mul_mont_256_sparse = mul_mont_256_sparse_adx;
constinit decltype(&mul_mont_256_generic) mul_mont_256_pm = mul_mont_256_pm_adx;
constinit decltype(&mul_mont_256_generic) mul_mont_256_p256 = mul_mont_256_p256_adx;
constinit decltype(&sqr_mont_256_generic) sqr_mont_256_p256 = sqr_mont_256_p256_adx;
#else
extern const bool cpu_has_adx = []() noexcept {
    // TODO(clang-19): __builtin_cpu_supports("adx") is available since Clang 19.
    unsigned eax = 0;
    unsigned ebx = 0;
    unsigned ecx = 0;
    unsigned edx = 0;
    return __get_cpuid_count(7, 0, &eax, &ebx, &ecx, &edx) != 0 && (ebx & bit_BMI2) != 0 &&
           (ebx & bit_ADX) != 0;
}();

constinit decltype(&mul_mont_256_generic) mul_mont_256 = mul_mont_256_generic;
constinit decltype(&mul_mont_256_generic) mul_mont_256_sparse = mul_mont_256_generic;
constinit decltype(&mul_mont_256_generic) mul_mont_256_pm = mul_mont_256_generic;
constinit decltype(&mul_mont_256_generic) mul_mont_256_p256 = mul_mont_256_generic;
constinit decltype(&sqr_mont_256_generic) sqr_mont_256_p256 = sqr_mont_256_generic;

namespace
{
/// Selects the BMI2 and ADX kernels if the CPU has them.
[[maybe_unused]] const bool adx_kernels_selected = []() noexcept {
    if (!cpu_has_adx)
        return false;
    mul_mont_256 = mul_mont_256_adx;
    mul_mont_256_sparse = mul_mont_256_sparse_adx;
    mul_mont_256_pm = mul_mont_256_pm_adx;
    mul_mont_256_p256 = mul_mont_256_p256_adx;
    sqr_mont_256_p256 = sqr_mont_256_p256_adx;
    return true;
}();
}  // namespace
#endif
#endif
}  // namespace evmone::crypto

#endif
