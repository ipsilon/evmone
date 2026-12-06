// evmone: Fast Ethereum Virtual Machine implementation
// Copyright 2023 The evmone Authors.
// SPDX-License-Identifier: Apache-2.0

#include "bn254.hpp"
#include "mul_mont_adx.hpp"

namespace evmone::crypto::bn254
{
static_assert(AffinePoint{} == 0, "default constructed is the point at infinity");

bool validate(const AffinePoint& pt) noexcept
{
    const auto yy = pt.y * pt.y;
    const auto xxx = pt.x * pt.x * pt.x;
    const auto on_curve = yy == xxx + Curve::B;
    return on_curve || pt == 0;
}

namespace
{
#ifdef __x86_64__
/// The curve with the field multiplication kernel inlined. Requires the BMI2 and ADX instructions.
struct CurveAdx : Curve
{
    using Fp = ecc::FieldElement<FpSpec, ModArithAdx<FpSpec::ORDER>>;
};
#endif

/// Computes [c]P with the field arithmetic of the curve C: Curve or CurveAdx.
template <typename C>
AffinePoint mul(const AffinePoint& pt, const uint256& c) noexcept
{
    if (pt == 0)
        return pt;

    if (c == 0)
        return {};

    // Optimized using field endomorphism with scalar decomposition.
    // See ecc::decompose() for more details.
    const auto [k1, k2] = ecc::decompose<Curve>(c);

    // The odd multiples of ±P for k₁ and their images under the endomorphism (x, y) ↦ (βx, y),
    // negated if the signs differ, for k₂, with the common Z coordinate z. The endomorphism
    // commutes with the isomorphism of odd_multiples_common_z().
    static constexpr size_t N = 8;
    static constexpr auto BETA = std::bit_cast<typename C::Fp>(Curve::BETA);
    const auto [x, y] = std::bit_cast<ecc::AffinePoint<C>>(pt);
    const auto [p_multiples, z] = ecc::odd_multiples_common_z<C, N>({x, k1.sign ? -y : y});
    std::array<ecc::AffinePoint<C>, N> q_multiples;
    for (size_t i = 0; i < N; ++i)
    {
        const auto& m = p_multiples[i];
        q_multiples[i] = {BETA * m.x, k1.sign != k2.sign ? -m.y : m.y};
    }
    auto pr = msm(k1.value, p_multiples, k2.value, q_multiples);
    pr.z = pr.z * z;
    const auto r = ecc::to_affine(pr);
    if constexpr (std::is_same_v<C, Curve>)
        return r;
    else  // The values of CurveAdx may be not reduced, see ModArithAdx::LAZY.
        return {Fq{r.x.value()}, Fq{r.y.value()}};
}
}  // namespace

AffinePoint mul(const AffinePoint& pt, const uint256& c) noexcept
{
#ifdef __x86_64__
    if (cpu_has_adx)
        return mul<CurveAdx>(pt, c);
#endif
    return mul<Curve>(pt, c);
}
}  // namespace evmone::crypto::bn254
