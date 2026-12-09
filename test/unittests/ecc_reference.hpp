// evmone: Fast Ethereum Virtual Machine implementation
// Copyright 2026 The evmone Authors.
// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <evmone_precompiles/ecc.hpp>

// Simple implementations of elliptic curve operations, to check the library against.
namespace evmone::crypto::ecc
{
/// Elliptic curve point addition in Jacobian coordinates.
///
/// Computes P ⊕ Q for two points in Jacobian coordinates on the elliptic curve.
/// This procedure handles all inputs (e.g. doubling or points at infinity).
template <typename Curve>
constexpr JacobianPoint<Curve> add(
    const JacobianPoint<Curve>& p, const JacobianPoint<Curve>& q) noexcept
{
    if (q == 0)
        return p;
    const auto z2z2 = sqr(q.z);
    return add(p, q, z2z2, q.z * z2z2);
}

/// Elliptic curve point addition in affine coordinates.
///
/// Computes P ⊕ Q for two points in affine coordinates on the elliptic curve.
/// This procedure handles all inputs (e.g. doubling or points at infinity).
/// The produced result is also in affine coordinates. Therefore, this is useful only for one-off
/// additions, as otherwise multiple additions would be inefficient due to repeated inversions.
template <typename Curve>
AffinePoint<Curve> add_affine(const AffinePoint<Curve>& p, const AffinePoint<Curve>& q) noexcept
{
    if (p == 0)
        return q;
    if (q == 0)
        return p;

    const auto& [x1, y1] = p;
    const auto& [x2, y2] = q;

    // Use classic formula for point addition.
    // https://en.wikipedia.org/wiki/Elliptic_curve_point_multiplication#Point_operations

    auto dx = x2 - x1;
    auto dy = y2 - y1;
    if (dx == 0)
    {
        if (dy != 0)    // For opposite points
            return {};  // return the point at infinity.

        // For coincident points find the slope of the tangent line.
        const auto xx = sqr(x1);
        dy = xx + xx + xx;
        if constexpr (Curve::A != 0)
            dy = dy + typename Curve::Fp{Curve::A};
        dx = y1 + y1;
        assert(dx != 0);  // 2-torsion (y=0): unreachable for prime-order curves.
    }
    const auto slope = dy / dx;

    const auto xr = sqr(slope) - x1 - x2;
    const auto yr = slope * (x1 - xr) - y1;
    return {xr, yr};
}

/// Computes scalar multiplication [c]P.
/// Not constant-time: execution time depends on the scalar value.
/// Safe for EVM precompiles (public calldata), not for secret key operations.
template <typename Curve>
JacobianPoint<Curve> mul(const AffinePoint<Curve>& p, typename Curve::uint_type c) noexcept
{
    // Reduce the scalar by the curve group order.
    // This allows using more efficient add algorithm in the loop because doubling cannot happen.
    while (true)
    {
        const auto [reduced_c, less_than] = subc(c, Curve::ORDER);
        if (less_than) [[likely]]
            break;
        // TODO: Untested and untestable via precompile call (for secp256r1).
        c = reduced_c;
    }

    JacobianPoint<Curve> r;
    for (size_t i = bit_width(c); i != 0; --i)
    {
        r = ecc::dbl(r);
        if (bit_test(c, i - 1))
            r = ecc::add(r, p);
    }
    return r;
}

/// Computes multi-scalar multiplication of u×P ⊕ v×Q.
///
/// Not constant-time. See mul() for details.
/// The implementation uses the "Straus-Shamir trick": https://eprint.iacr.org/2003/257.pdf#page=7.
template <typename Curve>
JacobianPoint<Curve> msm(const typename Curve::uint_type& u, const AffinePoint<Curve>& p,
    const typename Curve::uint_type& v, const AffinePoint<Curve>& q)
{
    const auto bit_width = intx::bit_width(u | v);
    if (bit_width == 0)
        return {};

    // Precompute affine P + Q. Works correctly if P == Q.
    const auto h = add_affine(p, q);

    // Create lookup table for points. The index 0 is unused.
    // TODO: Put 0 at index 0 and use it in the loop to avoid the branch.
    const AffinePoint<Curve>* const points[]{nullptr, &p, &q, &h};

    // Every point operation constructs its result in the other of two buffers. Assigning the result
    // to the input would copy the point with 16-byte loads which miss the store forwarding.
    JacobianPoint<Curve> buffers[2];
    auto* r = &buffers[0];
    auto* next = &buffers[1];
    const auto update = [&](const auto& op) {
        ::new (static_cast<void*>(next)) JacobianPoint<Curve>(op(*r));
        std::swap(r, next);
    };

    for (auto i = bit_width; i != 0; --i)
    {
        update([](const auto& a) { return dbl(a); });

        const auto u_bit = bit_test(u, i - 1);
        const auto v_bit = bit_test(v, i - 1);
        const auto idx = 2 * size_t{v_bit} + size_t{u_bit};
        if (idx == 0)
            continue;
        update([&](const auto& a) { return add(a, *points[idx]); });
    }

    return *r;
}
}  // namespace evmone::crypto::ecc
