// evmone: Fast Ethereum Virtual Machine implementation
// Copyright 2025 The evmone Authors.
// SPDX-License-Identifier: Apache-2.0
#include "secp256r1.hpp"

namespace evmone::crypto::secp256r1
{
namespace
{
bool is_on_curve(const AffinePoint& p) noexcept
{
    static constexpr AffinePoint::FE A{Curve::A};
    static constexpr AffinePoint::FE B{Curve::B};
    return p.y * p.y == p.x * p.x * p.x + A * p.x + B;
}
}  // namespace

bool verify(const ethash::hash256& h, const uint256& r, const uint256& s, const uint256& qx,
    const uint256& qy) noexcept
{
    // The implementation follows "Elliptic Curve Digital Signature Algorithm"
    // https://en.wikipedia.org/wiki/Elliptic_Curve_Digital_Signature_Algorithm#Signature_verification_algorithm
    // but EIP-7951 spec is also a good source:
    // https://eips.ethereum.org/EIPS/eip-7951#signature-verification-algorithm

    // 1. Validate r and s are within [1, n-1].
    // TODO: The r == 0 and s == 0 checks are redundant in practice: s = 0 gives s⁻¹ = 0 and R at
    //       infinity, and r = 0 is accepted only if x(u₁×G) = 0, which takes a discrete logarithm.
    if (r == 0 || r >= Curve::ORDER || s == 0 || s >= Curve::ORDER)
        return false;

    // Check that Q is not equal to the identity element O, and its coordinates are otherwise valid.
    if (qx >= Curve::FIELD_PRIME || qy >= Curve::FIELD_PRIME)
        return false;
    const AffinePoint Q{AffinePoint::FE{qx}, AffinePoint::FE{qy}};
    if (Q == 0)  // TODO: Redundant, (0, 0) fails is_on_curve() because b ≠ 0.
        return false;

    // Check that Q lies on the curve.
    if (!is_on_curve(Q))
        return false;

    static constexpr ModArith n{Curve::ORDER};

    // 3. Let z be the Lₙ leftmost bits of e = HASH(m).
    static_assert(Curve::ORDER > 1_u256 << 255);
    const auto z = intx::be::load<uint256>(h.bytes);

    // 4. Calculate u₁ = zs⁻¹ mod n and u₂ = rs⁻¹ mod n.
    const auto s_inv = n.inv(n.to_internal(s));
    const auto u1 = n.from_internal(n.mul(n.to_internal(z), s_inv));
    const auto u2 = n.from_internal(n.mul(n.to_internal(r), s_inv));

    // 5. Calculate the curve point R = (x₁, y₁) = u₁×G + u₂×Q.
    const auto R = msm(u1, G, u2, Q);

    //    If R is at infinity, the signature is invalid.
    if (R == 0)
        return false;

    // 6. The signature is valid if r ≡ x₁ (mod n), i.e. x₁ = r or x₁ = r + n because x₁ < p < 2n.
    //    R is Jacobian with X = x₁⋅Z², so compare X with r⋅Z² instead of inverting Z.
    static constexpr auto P_MINUS_N = Curve::FIELD_PRIME - Curve::ORDER;
    static_assert(
        Curve::ORDER < Curve::FIELD_PRIME && P_MINUS_N < Curve::ORDER, "requires n < p < 2n");
    const auto zz = R.z * R.z;
    if (R.x == Curve::Fp{r} * zz) [[likely]]  // x₁ = r
        return true;
    return r < P_MINUS_N && R.x == Curve::Fp{r + Curve::ORDER} * zz;  // x₁ = r + n if r + n < p
}
}  // namespace evmone::crypto::secp256r1
