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
