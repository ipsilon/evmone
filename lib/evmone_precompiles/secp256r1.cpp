// evmone: Fast Ethereum Virtual Machine implementation
// Copyright 2025 The evmone Authors.
// SPDX-License-Identifier: Apache-2.0
#include "secp256r1.hpp"
#include "mul_mont_adx.hpp"

namespace evmone::crypto::secp256r1
{
namespace
{
#ifdef __x86_64__
struct CurveAdx : WithAdx<Curve>
{};
#endif

/// Returns the odd multiples G, 3G, …, 511G of the generator on the curve C, for the width-10 NAF
/// of u₁. Computes them at the first call.
template <typename C>
const std::array<ecc::AffinePoint<C>, 256>& g_multiples() noexcept
{
    static const auto multiples =
        ecc::odd_multiples<C, 256>(ecc::AffinePoint<C>{G.x.value(), G.y.value()});
    return multiples;
}

template <typename C>
bool is_on_curve(const ecc::AffinePoint<C>& p) noexcept
{
    static constexpr typename C::Fp A{C::A};
    static constexpr typename C::Fp B{C::B};
    return sqr(p.y) == sqr(p.x) * p.x + A * p.x + B;
}

/// Verifies the signature on the curve C.
template <typename C>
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
    if (r == 0 || r >= C::ORDER || s == 0 || s >= C::ORDER)
        return false;

    // Check that the coordinates of Q are valid.
    if (qx >= C::FIELD_PRIME || qy >= C::FIELD_PRIME)
        return false;
    const ecc::AffinePoint<C> Q{typename C::Fp{qx}, typename C::Fp{qy}};

    // Check that Q lies on the curve. This also checks that Q is not the identity element O,
    // (0, 0), because b ≠ 0.
    if (!is_on_curve(Q))
        return false;

    static constexpr ModArith n{C::ORDER};

    // 3. Let z be the Lₙ leftmost bits of e = HASH(m).
    static_assert(C::ORDER > 1_u256 << 255);
    const auto z = intx::be::load<uint256>(h.bytes);

    // 4. Calculate u₁ = zs⁻¹ mod n and u₂ = rs⁻¹ mod n.
    const auto s_inv = n.inv(n.to_internal(s));
    const auto u1 = n.from_internal(n.mul(n.to_internal(z), s_inv));
    const auto u2 = n.from_internal(n.mul(n.to_internal(r), s_inv));

    // 5. Calculate the curve point R = (x₁, y₁) = u₁×G + u₂×Q.
    const auto R = msm(u1, g_multiples<C>(), u2, Q);

    //    If R is at infinity, the signature is invalid.
    if (R == 0)
        return false;

    // 6. The signature is valid if r ≡ x₁ (mod n), i.e. x₁ = r or x₁ = r + n because x₁ < p < 2n.
    //    R is Jacobian with X = x₁⋅Z², so compare X with r⋅Z² instead of inverting Z.
    static constexpr auto P_MINUS_N = C::FIELD_PRIME - C::ORDER;
    static_assert(C::ORDER < C::FIELD_PRIME && P_MINUS_N < C::ORDER, "requires n < p < 2n");
    const auto zz = sqr(R.z);
    if (R.x == typename C::Fp{r} * zz) [[likely]]  // x₁ = r
        return true;
    return r < P_MINUS_N && R.x == typename C::Fp{r + C::ORDER} * zz;  // x₁ = r + n if r + n < p
}
}  // namespace

bool verify(const ethash::hash256& h, const uint256& r, const uint256& s, const uint256& qx,
    const uint256& qy) noexcept
{
#ifdef __x86_64__
    if (cpu_has_adx)
        return verify<CurveAdx>(h, r, s, qx, qy);
#endif
    return verify<Curve>(h, r, s, qx, qy);
}
}  // namespace evmone::crypto::secp256r1
