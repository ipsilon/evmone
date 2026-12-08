// evmone: Fast Ethereum Virtual Machine implementation
// Copyright 2025 The evmone Authors.
// SPDX-License-Identifier: Apache-2.0

#include "mulmod.hpp"

namespace evmone::crypto
{
namespace
{
/// Computes the step i of the almost Montgomery multiplication with the Coarsely Integrated
/// Operand Scanning (CIOS) method: adds x[]⋅y_i to t[], or for the first step sets t[] to it, then
/// adds the multiple of mod[] that cancels the low word, and shifts t[] down by a word, the carry
/// in and out being its top bit. t must not alias x.
[[gnu::always_inline]] inline bool cios_step(std::span<uint64_t> t, std::span<const uint64_t> x,
    uint64_t y_i, bool first, std::span<const uint64_t> mod, uint64_t mod_inv, bool carry) noexcept
{
    const auto n = t.size();
    const auto c1 = first ? crypto::mul(t, x, y_i) : addmul(t, t, x, y_i);

    const auto m = t[0] * mod_inv;
    // The low word of mod[0]⋅m + t[0] is 0, so it carries out exactly when t[0] != 0.
    assert(mod[0] * m + t[0] == 0);
    const auto p_hi = umul(mod[0], m)[1] + uint64_t{t[0] != 0};

    const auto c3 = addmul(t.first(n - 1), t.subspan(1), mod.subspan(1), m, p_hi);
    std::tie(t[n - 1], carry) = intx::addc(c1, c3, carry);
    return carry;
}

/// The almost Montgomery multiplication for 4 words. r may alias x and y.
void mul_amm_256(std::span<uint64_t, 4> r, std::span<const uint64_t, 4> x,
    std::span<const uint64_t, 4> y, std::span<const uint64_t, 4> mod, uint64_t mod_inv) noexcept
{
    assert(mod[0] * mod_inv + 1 == 0);  // The negative modulus inverse identity.

    // Local accumulator t[] avoids aliasing penalties when r overlaps x or y.
    std::array<uint64_t, 4> t;  // NOLINT(*-pro-type-member-init)
    auto carry = cios_step(t, x, y[0], true, mod, mod_inv, false);
#pragma GCC unroll 3
    for (size_t i = 1; i != 4; ++i)
        carry = cios_step(t, x, y[i], false, mod, mod_inv, carry);

    assert(!carry || less(t, mod));  // carry => t < mod.
    if (carry)
        sub(t, mod);

    std::ranges::copy(t, r.begin());
}
}  // namespace

EVMONE_PRESERVE_NONE void sqr_n_amm_256_generic(
    uint64_t* r, const uint64_t* x, size_t k, const uint64_t* mod, uint64_t mod_inv) noexcept
{
    const std::span<uint64_t, 4> rs{r, 4};
    if (r != x)
        std::copy_n(x, 4, r);
    for (; k != 0; --k)
        mul_amm_256(rs, rs, rs, std::span<const uint64_t, 4>{mod, 4}, mod_inv);
}

EVMONE_PRESERVE_NONE void mul_amm_generic(uint64_t* r_ptr, const uint64_t* x_ptr,
    const uint64_t* y_ptr, const uint64_t* mod_ptr, uint64_t mod_inv, size_t n) noexcept
{
    if (n == 4)
    {
        mul_amm_256(std::span<uint64_t, 4>{r_ptr, 4}, std::span<const uint64_t, 4>{x_ptr, 4},
            std::span<const uint64_t, 4>{y_ptr, 4}, std::span<const uint64_t, 4>{mod_ptr, 4},
            mod_inv);
        return;
    }
    const std::span r{r_ptr, n};
    const std::span x{x_ptr, n};
    const std::span y{y_ptr, n};
    const std::span mod{mod_ptr, n};

    // GCC 11-13 generate several times slower loops without these facts.
    INTX_REQUIRE(n > 0);
    INTX_REQUIRE(mod.back() != 0);
    INTX_REQUIRE(mod[0] * mod_inv + 1 == 0);                     // Negative mod inverse identity.
    INTX_REQUIRE(r.data() != x.data() && r.data() != y.data());  // r must not alias inputs.

    auto carry = cios_step(r, x, y[0], true, mod, mod_inv, false);
    for (size_t i = 1; i != n; ++i)
        carry = cios_step(r, x, y[i], false, mod, mod_inv, carry);

    assert(!carry || less(r, mod));  // carry => r < mod.
    if (carry)
        sub(r, mod);
}

EVMONE_PRESERVE_NONE void redc_generic(
    uint64_t* x_ptr, const uint64_t* mod_ptr, uint64_t mod_inv, size_t n) noexcept
{
    const std::span x{x_ptr, n};
    const std::span mod{mod_ptr, n};

    INTX_REQUIRE(n > 0);
    INTX_REQUIRE(mod.back() != 0);
    INTX_REQUIRE(mod[0] * mod_inv + 1 == 0);  // Negative mod inverse identity.

    const auto x_lo = x.subspan(0, n - 1);
    const auto x_hi = x.subspan(1);
    const auto mod_hi = mod.subspan(1);

    // The accumulator is x[] and its top bit. Each iteration adds q⋅mod, which cancels x[0],
    // and shifts the accumulator by a word.
    bool top = false;
    for (size_t i = 0; i != n; ++i)
    {
        const auto q = x[0] * mod_inv;
        const auto p = umul(mod[0], q) + x[0];
        assert(p[0] == 0);  // The lowest word is canceled by q.

        const auto c = addmul(x_lo, x_hi, mod_hi, q, p[1]);
        std::tie(x[n - 1], top) = intx::addc(c, uint64_t{0}, top);
    }
    assert(!top);  // The result is at most mod.
}

}  // namespace evmone::crypto
