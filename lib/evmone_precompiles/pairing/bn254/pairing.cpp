// evmone: Fast Ethereum Virtual Machine implementation
// Copyright 2024 The evmone Authors.
// SPDX-License-Identifier: Apache-2.0

#include "../../bn254.hpp"
#include "fields.hpp"
#include "utils.hpp"

namespace evmone::crypto::bn254
{
namespace
{
/// Multiplies the Fq^6 element a by b0 + b1·v (Beuchat et al., ePrint 2010/354, Algorithm 15).
constexpr Fq6 mul_by_01(const Fq6& a, const Fq2& b0, const Fq2& b1) noexcept
{
    const auto& [a0, a1, a2] = a;
    const auto t0 = a0 * b0;
    const auto t1 = a1 * b1;
    // The paper computes a2·b1 as (a1 + a2)·b1 − t1.
    return {a2 * b1 * ksi + t0, (a0 + a1) * (b0 + b1) - t0 - t1, a2 * b0 + t1};
}

/// Multiplies `f` by the value of the line at the point (x, y), see Line
/// (Beuchat et al., ePrint 2010/354, Algorithm 21).
constexpr void mul_by_line(Fq12& f, const Line& line, const Fq& x, const Fq& y) noexcept
{
    // The line value is b0 + b1·w with b0 = line.t0·y and b1 = line.t1·x + line.t2·v.
    const auto b0 = line.t0 * y;
    const auto b10 = line.t1 * x;
    const auto& b11 = line.t2;

    const auto& [a0, a1] = f;
    const Fq6 t0{a0[0] * b0, a0[1] * b0, a0[2] * b0};  // Algorithm 14
    const auto t1 = mul_by_01(a1, b10, b11);
    // The paper's step 4 misprints the sum t2 = b0 + b1 as (b0 + b10)·v + b11·v.
    const auto c1 = mul_by_01(a0 + a1, b0 + b10, b11) - t0 - t1;
    f = {t0 + GAMMA * t1, c1};
}

/// The signed digits of the ate loop count 6x+2 = 29793968203157093288, most significant first,
/// with the leading 1 omitted. This is a semi-NAF: adjacent non-zeros occur only at the leading
/// 1, 1, which the non-adjacent form spells as 1, 0, -1. Both have 22 non-zero digits, but this
/// one is a digit shorter, i.e. one loop iteration less.
// clang-format off
inline constexpr int8_t ATE_LOOP_COUNT_DIGITS[] = {
     1,  0,  1,  0,  0,  0, -1,  0, -1,  0,  0,  0, -1,  0,  1,  0,
    -1,  0,  0, -1,  0,  0,  0,  0,  0,  1,  0,  0, -1,  0,  1,  0,
     0, -1,  0,  0,  0,  0, -1,  0,  1,  0,  0,  0, -1,  0, -1,  0,
     0,  1,  0,  0,  0, -1,  0,  0, -1,  0,  1,  0,  1,  0,  0,  0,
};
// clang-format on

/// Miller loop for all the pairs at once,
/// according to https://eprint.iacr.org/2010/354.pdf Algorithm 1.
Fq12 multi_miller_loop(std::span<const std::pair<AffinePoint, ExtPoint>> pairs) noexcept
{
    // The running point of every pair; starting at Q applies the omitted leading digit 1.
    // TODO: Avoid the allocation: from Osaka, at most 492 pairs fit the transaction gas limit
    //   (EIP-7825). Before Osaka, the number of pairs is limited only by the block gas limit.
    std::vector<ecc::JacobianPoint<E2>> Ts;
    Ts.reserve(pairs.size());
    for (const auto& [_, Q] : pairs)
        Ts.emplace_back(Q);

    auto f = Fq12::one();

    for (const auto digit : ATE_LOOP_COUNT_DIGITS)
    {
        // The f <- f^2 * line recurrence is multiplicative over the pairs, so a single
        // accumulator serves them all: one squaring per iteration instead of one per pair.
        f = square(f);

        for (size_t j = 0; j != pairs.size(); ++j)
        {
            const auto& [P, Q] = pairs[j];
            if (P == 0 || Q == 0)  // A pair with a point at infinity contributes 1.
                continue;

            auto& T = Ts[j];
            mul_by_line(f, dbl_with_line(T), P.x, P.y);
            if (digit != 0)
                mul_by_line(f, add_with_line(T, digit > 0 ? Q : -Q), P.x, P.y);
        }
    }

    for (size_t j = 0; j != pairs.size(); ++j)
    {
        const auto& [P, Q] = pairs[j];
        if (P == 0 || Q == 0)
            continue;

        // Frobenius endomorphism for point Q from twisted curve over Fq2 field.
        // It's essentially untwist -> frobenius -> twist chain of transformation.
        const auto Q1 = endomorphism<1>(Q);

        // Similar to above one. It makes untwist -> frobenius^2 -> twist transformation plus
        // negation according to miller loop spec.
        const auto nQ2 = -endomorphism<2>(Q);

        auto& T = Ts[j];
        mul_by_line(f, add_with_line(T, Q1), P.x, P.y);
        mul_by_line(f, line_through(T, nQ2), P.x, P.y);
    }

    return f;
}

/// Final exponentiation formula.
/// Based on https://eprint.iacr.org/2010/354.pdf 4.2 Algorithm 31.
Fq12 final_exp(const Fq12& v) noexcept
{
    auto f = v;
    auto f1 = f.conjugate();

    f = f1 * f.inv();            // easy 1
    f = endomorphism<2>(f) * f;  // easy 2

    f1 = f.conjugate();

    const auto ft1 = cyclotomic_pow_to_X(f);
    const auto ft2 = cyclotomic_pow_to_X(ft1);
    const auto ft3 = cyclotomic_pow_to_X(ft2);
    const auto fp1 = endomorphism<1>(f);
    const auto fp2 = endomorphism<2>(f);
    const auto fp3 = endomorphism<3>(f);
    const auto y0 = fp1 * fp2 * fp3;
    const auto y1 = f1;
    const auto y2 = endomorphism<2>(ft2);
    const auto y3 = endomorphism<1>(ft1).conjugate();
    const auto y4 = (endomorphism<1>(ft2) * ft1).conjugate();
    const auto y5 = ft2.conjugate();
    const auto y6 = (endomorphism<1>(ft3) * ft3).conjugate();

    auto t0 = cyclotomic_square(y6) * y4 * y5;
    auto t1 = y3 * y5 * t0;
    t0 = t0 * y2;
    t1 = cyclotomic_square(t1) * t0;
    t1 = cyclotomic_square(t1);
    t0 = t1 * y1;
    t1 = t1 * y0;
    t0 = cyclotomic_square(t0);
    return t1 * t0;
}
}  // namespace

std::optional<bool> pairing_check(std::span<const std::pair<AffinePoint, ExtPoint>> pairs) noexcept
{
    if (pairs.empty())
        return true;

    for (const auto& [p, q] : pairs)
    {
        if (!validate(p))
            return std::nullopt;

        // Verify that Q is on the curve and in the proper subgroup. This subgroup is much smaller
        // than the group containing all the points from the twisted curve over Fq2 field.
        // TODO: Fold q != 0 check into curve/subgroup checks.
        if (q != 0 && (!is_on_twisted_curve(q) || !g2_subgroup_check(q)))
            return std::nullopt;
    }

    return final_exp(multi_miller_loop(pairs)) == Fq12::one();
}
}  // namespace evmone::crypto::bn254
