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

    static constexpr auto BETA = std::bit_cast<typename C::Fp>(Curve::BETA);
    const auto [x, y] = std::bit_cast<ecc::AffinePoint<C>>(pt);
    const auto q = ecc::AffinePoint<C>{BETA * x, k2.sign ? -y : y};
    const auto p = ecc::AffinePoint<C>{x, k1.sign ? -y : y};
    const auto pr = msm(k1.value, p, k2.value, q);
    return std::bit_cast<AffinePoint>(ecc::to_affine(pr));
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
