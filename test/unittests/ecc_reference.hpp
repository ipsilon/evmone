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

/// Computes the scalar multiplication [c]P by double-and-add.
template <typename Curve>
JacobianPoint<Curve> mul(const AffinePoint<Curve>& p, const typename Curve::uint_type& c) noexcept
{
    JacobianPoint<Curve> r;
    for (auto i = bit_width(c); i != 0; --i)
    {
        r = dbl(r);
        if (bit_test(c, i - 1))
            r = add(r, p);
    }
    return r;
}

/// Computes the multi-scalar multiplication u×P ⊕ v×Q by double-and-add.
template <typename Curve>
JacobianPoint<Curve> msm(const typename Curve::uint_type& u, const AffinePoint<Curve>& p,
    const typename Curve::uint_type& v, const AffinePoint<Curve>& q) noexcept
{
    JacobianPoint<Curve> r;
    for (auto i = bit_width(u | v); i != 0; --i)
    {
        r = dbl(r);
        if (bit_test(u, i - 1))
            r = add(r, p);
        if (bit_test(v, i - 1))
            r = add(r, q);
    }
    return r;
}
}  // namespace evmone::crypto::ecc
