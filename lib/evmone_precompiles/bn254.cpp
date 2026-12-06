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

bool add(std::span<uint8_t, 64> out, std::span<const uint8_t, 128> in) noexcept
{
    // The arithmetic is on the plain values: for plain a and b the Montgomery multiplication gives
    // a⋅b⋅R⁻¹, which the formulas below make up for.
    static constexpr ModArith<uint256> ARITH{Curve::FIELD_PRIME};
    static constexpr auto& P = Curve::FIELD_PRIME;

    const auto x1 = be::unsafe::load<uint256>(&in[0]);
    const auto y1 = be::unsafe::load<uint256>(&in[32]);
    const auto x2 = be::unsafe::load<uint256>(&in[64]);
    const auto y2 = be::unsafe::load<uint256>(&in[96]);
    if (x1 >= P || y1 >= P || x2 >= P || y2 >= P) [[unlikely]]
        return false;

    // y² = x³ + 3 multiplied by R⁻²: (y²⋅R⁻¹)⋅R⁻¹ = (x²⋅R⁻¹)⋅x⋅R⁻¹ + 3⋅R⁻².
    static constexpr auto B_R2 = ARITH.from_internal(ARITH.from_internal(3));
    const auto is_valid = [](const uint256& x, const uint256& y) noexcept {
        return ARITH.from_internal(ARITH.mul(y, y)) ==
                   ARITH.add(ARITH.mul(ARITH.mul(x, x), x), B_R2) ||
               (x == 0 && y == 0);
    };
    if (!is_valid(x1, y1) || !is_valid(x2, y2)) [[unlikely]]
        return false;

    if (x1 == 0 && y1 == 0)
    {
        std::ranges::copy(in.subspan<64, 64>(), out.begin());
        return true;
    }
    if (x2 == 0 && y2 == 0)
    {
        std::ranges::copy(in.subspan<0, 64>(), out.begin());
        return true;
    }

    auto dx = ARITH.sub(x2, x1);
    auto dy = ARITH.sub(y2, y1);
    if (dx == 0)
    {
        if (dy != 0)  // For opposite points return the point at infinity.
        {
            std::ranges::fill(out, uint8_t{0});
            return true;
        }

        // For coincident points the slope of the tangent line: 3x²/(2y), with x² = x⋅(x⋅R)⋅R⁻¹.
        const auto xx = ARITH.mul(x1, ARITH.to_internal(x1));
        dy = ARITH.add(ARITH.add(xx, xx), xx);
        dx = ARITH.add(y1, y1);
        assert(dx != 0);  // 2-torsion (y=0): unreachable for prime-order curves.
    }

    // The slope dy/dx is the inverse of dx scaled by dy. The Montgomery multiplication by
    // slope⋅R is the plain multiplication by the slope.
    const auto slope = modinv_scaled(dx, dy, P);
    const auto slope_r = ARITH.to_internal(slope);
    const auto xr = ARITH.sub(ARITH.sub(ARITH.mul(slope_r, slope), x1), x2);
    const auto yr = ARITH.sub(ARITH.mul(slope_r, ARITH.sub(x1, xr)), y1);
    be::unsafe::store(&out[0], xr);
    be::unsafe::store(&out[32], yr);
    return true;
}

AffinePoint mul(const AffinePoint& pt, const uint256& c) noexcept
{
#ifdef __x86_64__
    if (cpu_has_adx)
        return mul<CurveAdx>(pt, c);
#endif
    return mul<Curve>(pt, c);
}
}  // namespace evmone::crypto::bn254
