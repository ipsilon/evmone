// evmone: Fast Ethereum Virtual Machine implementation
// Copyright 2024 The evmone Authors.
// SPDX-License-Identifier: Apache-2.0

#include "../../bn254.hpp"
#include "../../mul_mont_adx.hpp"
#include "fields.hpp"
#include "utils.hpp"

namespace evmone::crypto::bn254
{
namespace
{
/// Multiplies the Fq^6 element a by b0 + b1·v (Beuchat et al., ePrint 2010/354, Algorithm 15).
template <typename F>
constexpr Fq6T<F> mul_by_01(const Fq6T<F>& a, const Fq2T<F>& b0, const Fq2T<F>& b1) noexcept
{
    const auto& [a0, a1, a2] = a;
    const auto t0 = a0 * b0;
    const auto t1 = a1 * b1;
    // The paper computes a2·b1 as (a1 + a2)·b1 − t1.
    return {a2 * b1 * ksi + t0, (a0 + a1) * (b0 + b1) - t0 - t1, a2 * b0 + t1};
}

/// Multiplies `f` by the value of the line at the point (x, y), see Line
/// (Beuchat et al., ePrint 2010/354, Algorithm 21).
template <typename F>
constexpr void mul_by_line(Fq12T<F>& f, const Line<F>& line, const F& x, const F& y) noexcept
{
    // The line value is b0 + b1·w with b0 = line.t0·y and b1 = line.t1·x + line.t2·v.
    const auto b0 = line.t0 * y;
    const auto b10 = line.t1 * x;
    const auto& b11 = line.t2;

    const auto& [a0, a1] = f;
    const Fq6T<F> t0{a0[0] * b0, a0[1] * b0, a0[2] * b0};  // Algorithm 14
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

/// Checks the relation [6x+2]Q + ψ(Q) − ψ²(Q) + ψ³(Q) = 0 of the optimal ate pairing for the point
/// T = [6x+2]Q + ψ(Q) − ψ²(Q) of the Miller loop for Q after its last addition. Q of the twisted
/// curve is in G2 exactly when the relation holds: it is a G2 membership test by the criterion of
/// Y. Dai, K. Lin, C.-A. Zhao, Z. Zhou, https://eprint.iacr.org/2022/348, in the form of Theorem 3
/// of D. F. Aranha, G. Fotiadis, A. Guillevic, IACR Communications in Cryptology 1(3), 2024.
template <typename F>
bool check_g2_relation(const ProjPoint<F>& T, const ecc::AffinePoint<E2T<F>>& q) noexcept
{
    // T = −ψ³(Q) is the relation. Theorem 3 applies: 6x+2 + ψ − ψ² + ψ³ ≡ b0 + b1⋅ψ modulo the
    // characteristic polynomial ψ² − tψ + p gives gcd(b0² + b0⋅b1⋅t + b1²⋅p, #E′(Fq²)) = r.
    // T is never the point at infinity (see addition_line()).
    const auto nQ3 = -endomorphism<3>(q);
    assert(T.z != Fq2T<F>{});
    return T.x == nQ3.x * T.z && T.y == nQ3.y * T.z;
}

/// Checks that Q of the twisted curve is in G2 by the relation of check_g2_relation(), with the
/// point arithmetic of the Miller loop alone: for the pairs with P = 0, which the loop skips.
template <typename F>
bool is_in_g2(const ecc::AffinePoint<E2T<F>>& q) noexcept
{
    ProjPoint<F> T{q};
    for (const auto digit : ATE_LOOP_COUNT_DIGITS)
    {
        dbl_with_line(T);
        if (digit != 0)
            add_with_line(T, digit > 0 ? q : -q);
    }
    add_with_line(T, endomorphism<1>(q));
    add_with_line(T, -endomorphism<2>(q));
    return check_g2_relation(T, q);
}

/// Miller loop for all the pairs at once,
/// according to https://eprint.iacr.org/2010/354.pdf Algorithm 1.
/// For a pair with P ≠ 0 and Q ≠ 0, requires Q to be on the twisted curve and checks that Q is in
/// G2 with check_g2_relation(): returns nullopt if not.
template <typename F>
std::optional<Fq12T<F>> multi_miller_loop(
    std::span<const std::pair<AffinePoint, ExtPoint>> pairs) noexcept
{
    // The running point of every pair; starting at Q applies the omitted leading digit 1.
    // TODO: Avoid the allocation: from Osaka, at most 492 pairs fit the transaction gas limit
    //   (EIP-7825). Before Osaka, the number of pairs is limited only by the block gas limit.
    std::vector<ProjPoint<F>> Ts;
    Ts.reserve(pairs.size());
    for (const auto& [_, Q] : pairs)
        Ts.emplace_back(std::bit_cast<ecc::AffinePoint<E2T<F>>>(Q));

    auto f = Fq12T<F>::one();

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

            // The points with the arithmetic of F.
            const auto x = std::bit_cast<F>(P.x);
            const auto y = std::bit_cast<F>(P.y);
            const auto q = std::bit_cast<ecc::AffinePoint<E2T<F>>>(Q);

            auto& T = Ts[j];
            mul_by_line(f, dbl_with_line(T), x, y);
            if (digit != 0)
                mul_by_line(f, add_with_line(T, digit > 0 ? q : -q), x, y);
        }
    }

    for (size_t j = 0; j != pairs.size(); ++j)
    {
        const auto& [P, Q] = pairs[j];
        if (P == 0 || Q == 0)
            continue;

        const auto x = std::bit_cast<F>(P.x);
        const auto y = std::bit_cast<F>(P.y);
        const auto q = std::bit_cast<ecc::AffinePoint<E2T<F>>>(Q);

        // Frobenius endomorphism for point Q from twisted curve over Fq2 field.
        // It's essentially untwist -> frobenius -> twist chain of transformation.
        const auto Q1 = endomorphism<1>(q);

        // Similar to above one. It makes untwist -> frobenius^2 -> twist transformation plus
        // negation according to miller loop spec.
        const auto nQ2 = -endomorphism<2>(q);

        auto& T = Ts[j];
        mul_by_line(f, add_with_line(T, Q1), x, y);
        mul_by_line(f, add_with_line(T, nQ2), x, y);
        if (!check_g2_relation(T, q))
            return std::nullopt;
    }

    return f;
}

/// Computes f^(s⋅(p¹² − 1)/r) with s = 2x⋅(6x² + 3x + 1). As s is coprime to r, the result is 1
/// exactly when the final exponentiation f^((p¹² − 1)/r) is 1. The hard part is the method of
/// Fuentes-Castañeda et al. (SAC 2011) as in Duquesne, Ghammam, ePrint 2015/192, Algorithm 6.
template <typename F>
Fq12T<F> final_exp(const Fq12T<F>& v) noexcept
{
    auto f = v;
    auto f1 = f.conjugate();

    f = f1 * f.inv();            // easy 1
    f = endomorphism<2>(f) * f;  // easy 2

    // In the cyclotomic subgroup, the inverse is the conjugate: the algorithm's powers by −x are
    // the conjugates of the powers by x, and its t4 = (t3^−x)^−1 is t3^x.
    auto t0 = cyclotomic_pow_to_X(f).conjugate();
    t0 = cyclotomic_square(t0);
    auto t1 = cyclotomic_square(t0);
    t1 = t0 * t1;
    auto t2 = cyclotomic_pow_to_X(t1).conjugate();
    auto t3 = t1.conjugate();
    t1 = t2 * t3;
    t3 = cyclotomic_square(t2);
    auto t4 = cyclotomic_pow_to_X(t3);
    t4 = t4 * t1;
    t3 = t4 * t0;
    t0 = t2 * t4;
    t0 = t0 * f;
    t2 = endomorphism<1>(t3);
    t0 = t2 * t0;
    t2 = endomorphism<2>(t4);
    t0 = t2 * t0;
    t2 = f.conjugate();
    t2 = t2 * t3;
    t2 = endomorphism<3>(t2);
    t0 = t2 * t0;
    return t0;
}

/// Computes pairing_check() for non-empty pairs with the arithmetic of the base field F.
template <typename F>
std::optional<bool> check_pairs(std::span<const std::pair<AffinePoint, ExtPoint>> pairs) noexcept
{
    for (const auto& [p, q] : pairs)
    {
        if (!validate(p))
            return std::nullopt;

        // Verify that Q is on the curve and in the proper subgroup. This subgroup is much smaller
        // than the group containing all the points from the twisted curve over Fq2 field.
        // The Miller loop checks the subgroup, except for P = 0, which skips the loop.
        // is_in_g2() checks it then.
        // TODO: Fold q != 0 check into curve/subgroup checks.
        const auto q_f = std::bit_cast<ecc::AffinePoint<E2T<F>>>(q);
        if (q != 0 && (!is_on_twisted_curve(q_f) || (p == 0 && !is_in_g2<F>(q_f))))
            return std::nullopt;
    }

    const auto f = multi_miller_loop<F>(pairs);
    if (!f)
        return std::nullopt;
    return final_exp(*f) == Fq12T<F>::one();
}

#ifdef __x86_64__
/// The base field with the multiplication kernel inlined. Requires the BMI2 and ADX instructions.
using FqAdx = ecc::FieldElement<Curve::FpSpec, ModArithAdx<Curve::FpSpec::ORDER>>;
#endif
}  // namespace

std::optional<bool> pairing_check(std::span<const std::pair<AffinePoint, ExtPoint>> pairs) noexcept
{
    if (pairs.empty())
        return true;

#ifdef __x86_64__
    if (cpu_has_adx)
        return check_pairs<FqAdx>(pairs);
#endif
    return check_pairs<Fq>(pairs);
}
}  // namespace evmone::crypto::bn254
