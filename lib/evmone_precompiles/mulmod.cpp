// evmone: Fast Ethereum Virtual Machine implementation
// Copyright 2025 The evmone Authors.
// SPDX-License-Identifier: Apache-2.0

#include "mulmod.hpp"

namespace evmone::crypto
{
void mul_amm_256(std::span<uint64_t, 4> r, std::span<const uint64_t, 4> x,
    std::span<const uint64_t, 4> y, std::span<const uint64_t, 4> mod, uint64_t mod_inv) noexcept
{
    static constexpr size_t N = 4;

    assert(mod[0] * mod_inv + 1 == 0);  // The negative modulus inverse identity.

    // Local accumulator t[] avoids aliasing penalties when r overlaps x or y.
    std::array<uint64_t, N> t;  // NOLINT(*-pro-type-member-init)
    const auto t_lo = std::span{t}.subspan<0, N - 1>();
    const auto t_hi = std::span{t}.subspan<1>();
    const auto mod_hi = mod.subspan<1>();

    // First iteration: t is uninitialized, so use mul instead of addmul.
    bool t_carry = false;
    {
        const auto c1 = mul(t, x, y[0]);

        const auto m = t[0] * mod_inv;
        // The low word of mod[0]⋅m + t[0] is 0, so it carries out exactly when t[0] != 0.
        assert(mod[0] * m + t[0] == 0);
        const auto p_hi = umul(mod[0], m)[1] + uint64_t{t[0] != 0};

        const auto c3 = addmul(t_lo, t_hi, mod_hi, m, p_hi);
        std::tie(t[N - 1], t_carry) = addc(c1, c3);
    }

    // Remaining 3 iterations.
#pragma GCC unroll N - 1
    for (size_t i = 1; i != N; ++i)
    {
        const auto c1 = addmul(t, t, x, y[i]);

        const auto m = t[0] * mod_inv;
        // The low word of mod[0]⋅m + t[0] is 0, so it carries out exactly when t[0] != 0.
        assert(mod[0] * m + t[0] == 0);
        const auto p_hi = umul(mod[0], m)[1] + uint64_t{t[0] != 0};

        const auto c3 = addmul(t_lo, t_hi, mod_hi, m, p_hi);
        std::tie(t[N - 1], t_carry) = addc(c1, c3, t_carry);
    }

    assert(!t_carry || less(t, mod));  // t_carry => t < mod.
    if (t_carry)
        sub(t, mod);

    // TODO(GCC): The copy is unrolled because GCC vectorizes it otherwise, and its 16-byte loads
    //   of t[] then wait for the 8-byte stores, which cannot be forwarded.
#pragma GCC unroll N
    for (size_t i = 0; i != N; ++i)
        r[i] = t[i];
}
}  // namespace evmone::crypto
