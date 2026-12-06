// evmone: Fast Ethereum Virtual Machine implementation
// Copyright 2023 The evmone Authors.
// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "modarith.hpp"
#include <optional>
#include <span>
#include <utility>

namespace evmone::crypto::ecc
{
template <int N>
struct Constant : std::integral_constant<int, N>
{
    consteval explicit(false) Constant(int v) noexcept
    {
        if (N != v)
            intx::unreachable();
    }
};
using zero_t = Constant<0>;
using one_t = Constant<1>;

/// The order specification (prime number) for a finite field.
template <typename T>
concept FieldSpec = requires { T::ORDER; };

/// A representation of an element in a prime field, with the modular arithmetic of Arith: ModArith
/// or a class derived from it.
template <FieldSpec Spec, typename Arith = ModArith<std::remove_const_t<decltype(Spec::ORDER)>>>
class FieldElement
{
    using uint_type = std::remove_const_t<decltype(Spec::ORDER)>;
    static constexpr Arith Fp{Spec::ORDER};

    /// The one in the internal form.
    static constexpr uint_type ONE_INTERNAL = Fp.to_internal(1);

    uint_type value_;

    /// Initializes the value directly with the result of op() in the internal ModArith form.
    template <typename Op>
    [[gnu::always_inline]] constexpr FieldElement(std::in_place_t, Op op) noexcept : value_{op()}
    {}

    /// Wraps a value into the Element type assuming it is already in the internal ModArith form.
    [[gnu::always_inline]] static constexpr FieldElement wrap(const uint_type& v) noexcept
    {
        FieldElement element;
        element.value_ = v;
        return element;
    }

public:
    /// The alias to the finite field's order.
    static constexpr auto& ORDER = Spec::ORDER;

    FieldElement() = default;

    constexpr explicit FieldElement(uint_type v) : value_{Fp.to_internal(v)} {}

    constexpr uint_type value() const noexcept { return Fp.from_internal(value_); }

    /// The valid range for from_bytes().
    enum class Range : bool
    {
        full,  ///< Valid in [0, ORDER).
        half,  ///< Valid in [0, ORDER/2].
    };

    template <Range R = Range::full>
    static constexpr std::optional<FieldElement> from_bytes(
        std::span<const uint8_t, sizeof(uint_type)> b) noexcept
    {
        constexpr auto LIMIT = R == Range::full ? ORDER : ORDER / 2 + 1;

        const auto x = intx::be::load<uint_type>(b);
        if (x >= LIMIT) [[unlikely]]
            return std::nullopt;
        return FieldElement{x};
    }

    constexpr void to_bytes(std::span<uint8_t, sizeof(uint_type)> b) const noexcept
    {
        intx::be::store(b, value());
    }


    constexpr explicit operator bool() const noexcept
    {
        return static_cast<bool>(Fp.reduce(value_));
    }

    friend constexpr bool operator==(const FieldElement& a, const FieldElement& b) noexcept
    {
        return Fp.reduce(a.value_) == Fp.reduce(b.value_);
    }

    [[gnu::always_inline]] friend constexpr bool operator==(const FieldElement& a, zero_t) noexcept
    {
        return !Fp.reduce(a.value_);
    }

    friend constexpr auto operator*(const FieldElement& a, const FieldElement& b) noexcept
    {
        // The out-of-line multiplication returns via memory: let it write to the result directly.
        // GCC otherwise copies the result with 16-byte loads which miss the store forwarding.
        return FieldElement{std::in_place, [&] { return Fp.mul(a.value_, b.value_); }};
    }

    friend constexpr auto sqr(const FieldElement& a) noexcept
    {
        return FieldElement{std::in_place, [&] { return Fp.sqr(a.value_); }};
    }

    /// Computes 9a + b.
    [[gnu::always_inline]] friend constexpr auto mul9_add(
        const FieldElement& a, const FieldElement& b) noexcept
    {
        if constexpr (requires { Fp.mul9_add(a.value_, b.value_); })
            return wrap(Fp.mul9_add(a.value_, b.value_));
        else
            return wrap(modmuladd9(Fp.reduce(a.value_), Fp.reduce(b.value_), ORDER));
    }

    /// Computes 9a - b.
    [[gnu::always_inline]] friend constexpr auto mul9_sub(
        const FieldElement& a, const FieldElement& b) noexcept
    {
        if constexpr (requires { Fp.mul9_sub(a.value_, b.value_); })
            return wrap(Fp.mul9_sub(a.value_, b.value_));
        else
            return wrap(modmuladd9(Fp.reduce(a.value_), ORDER - Fp.reduce(b.value_), ORDER));
    }

    /// Computes c0 = a0⋅b0 − a1⋅b1 and c1 = a0⋅b1 + a1⋅b0, the coefficients of the product
    /// (a0 + a1⋅u)⋅(b0 + b1⋅u) for u² = −1, if the arithmetic has mul_complex().
    /// The results may alias the arguments.
    [[gnu::always_inline]] friend void mul_complex(FieldElement& c0, FieldElement& c1,
        const FieldElement& a0, const FieldElement& a1, const FieldElement& b0,
        const FieldElement& b1) noexcept
        requires requires(uint_type& r, const uint_type& v) { Fp.mul_complex(r, r, v, v, v, v); }
    {
        Fp.mul_complex(c0.value_, c1.value_, a0.value_, a1.value_, b0.value_, b1.value_);
    }

    [[gnu::always_inline]] friend constexpr auto operator+(
        const FieldElement& a, const FieldElement& b) noexcept
    {
        return wrap(Fp.add(a.value_, b.value_));
    }

    [[gnu::always_inline]] FieldElement& operator+=(const FieldElement& b) noexcept
    {
        value_ = Fp.add(value_, b.value_);
        return *this;
    }

    [[gnu::always_inline]] friend constexpr auto operator-(
        const FieldElement& a, const FieldElement& b) noexcept
    {
        return wrap(Fp.sub(a.value_, b.value_));
    }

    [[gnu::always_inline]] friend constexpr auto operator-(const FieldElement& a) noexcept
    {
        return wrap(Fp.sub(0, a.value_));
    }

    /// Division returns 0 when the divisor is 0. See ModArith::inv().
    friend constexpr auto operator/(one_t, const FieldElement& a) noexcept
    {
        return wrap(Fp.inv(a.value_));
    }

    /// Division returns 0 when the divisor is 0. See ModArith::inv().
    friend constexpr auto operator/(const FieldElement& a, const FieldElement& b) noexcept
    {
        return wrap(Fp.mul(a.value_, Fp.inv(b.value_)));
    }

    /// Named 1/x inversion method. Needed in the pairing templates.
    /// Returns 0 when this element is 0. See ModArith::inv().
    constexpr auto inv() const noexcept { return wrap(Fp.inv(value_)); }

    /// Named one element. Needed in the pairing templates.
    static constexpr auto one() noexcept { return wrap(ONE_INTERNAL); }
};

/// The affine (two coordinates) point on an Elliptic Curve over a prime field.
template <typename Curve>
struct AffinePoint
{
    using FE = Curve::Fp;

    FE x;
    FE y;

    AffinePoint() = default;
    constexpr AffinePoint(const FE& x_, const FE& y_) noexcept : x{x_}, y{y_} {}

    /// Create the point from literal values. Only available when Curve defines uint_type.
    template <typename C = Curve>
        requires requires { typename C::uint_type; }
    consteval AffinePoint(const C::uint_type& x_value, const C::uint_type& y_value) noexcept
      : x{x_value}, y{y_value}
    {}

    friend constexpr bool operator==(const AffinePoint&, const AffinePoint&) = default;

    friend constexpr bool operator==(const AffinePoint& p, zero_t) noexcept
    {
        return p == AffinePoint{};
    }

    friend constexpr AffinePoint operator-(const AffinePoint& p) noexcept { return {p.x, -p.y}; }

    static constexpr std::optional<AffinePoint> from_bytes(
        std::span<const uint8_t, sizeof(FE) * 2> b) noexcept
    {
        const auto x = FE::from_bytes(b.template subspan<0, sizeof(FE)>());
        const auto y = FE::from_bytes(b.template subspan<sizeof(FE), sizeof(FE)>());
        if (!x.has_value() || !y.has_value()) [[unlikely]]
            return std::nullopt;
        return AffinePoint{*x, *y};
    }

    constexpr void to_bytes(std::span<uint8_t, sizeof(FE) * 2> b) const noexcept
    {
        x.to_bytes(b.template subspan<0, sizeof(FE)>());
        y.to_bytes(b.template subspan<sizeof(FE), sizeof(FE)>());
    }
};

/// Elliptic curve point in Jacobian coordinates (X, Y, Z)
/// representing the affine point (X/Z², Y/Z³).
template <typename Curve>
struct JacobianPoint
{
    using FE = Curve::Fp;
    FE x;
    FE y = FE::one();
    FE z;

    JacobianPoint() = default;
    constexpr JacobianPoint(const FE& x_, const FE& y_, const FE& z_) noexcept : x{x_}, y{y_}, z{z_}
    {}
    constexpr explicit JacobianPoint(const AffinePoint<Curve>& p) noexcept
      : x{p.x}, y{p.y}, z{FE::one()}
    {}

    friend constexpr bool operator==(const JacobianPoint& p, zero_t) noexcept { return p.z == 0; }

    friend constexpr bool operator==(const JacobianPoint& p, const JacobianPoint& q) noexcept
    {
        const auto& [x1, y1, z1] = p;
        const auto& [x2, y2, z2] = q;
        const auto z1z1 = sqr(z1);
        const auto z1z1z1 = z1z1 * z1;
        const auto z2z2 = sqr(z2);
        const auto z2z2z2 = z2z2 * z2;
        return x1 * z2z2 == x2 * z1z1 && y1 * z2z2z2 == y2 * z1z1z1;
    }

    friend constexpr JacobianPoint operator-(const JacobianPoint& p) noexcept
    {
        return {p.x, -p.y, p.z};
    }
};

/// Converts a point in Jacobian coordinates to affine coordinates.
template <typename Curve>
AffinePoint<Curve> to_affine(const JacobianPoint<Curve>& p) noexcept
{
    // This works correctly for the point at infinity (z == 0) because then z_inv == 0.
    const auto z_inv = 1 / p.z;
    const auto zz_inv = sqr(z_inv);
    const auto zzz_inv = zz_inv * z_inv;
    return {p.x * zz_inv, p.y * zzz_inv};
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
            dy += typename Curve::Fp{Curve::A};
        dx = y1 + y1;
        assert(dx != 0);  // 2-torsion (y=0): unreachable for prime-order curves.
    }
    const auto slope = dy / dx;

    const auto xr = sqr(slope) - x1 - x2;
    const auto yr = slope * (x1 - xr) - y1;
    return {xr, yr};
}

/// Elliptic curve point addition in Jacobian coordinates, given Z2² and Z2³ of Q.
///
/// Computes P ⊕ Q for two points in Jacobian coordinates on the elliptic curve, where Q comes
/// with its precomputed z2z2 = Z2² and z2z2z2 = Z2³ (the Chudnovsky coordinates).
/// This procedure handles all inputs (e.g. doubling or points at infinity).
template <typename Curve>
constexpr JacobianPoint<Curve> add(const JacobianPoint<Curve>& p, const JacobianPoint<Curve>& q,
    const typename Curve::Fp& z2z2, const typename Curve::Fp& z2z2z2) noexcept
{
    if (p == 0)
        return q;
    if (q == 0)
        // TODO: Untested and untestable via precompile call (for secp256k1 and secp256r1).
        return p;

    // Use the "add-1998-cmo-2" formula for curve in Jacobian coordinates.
    // The cost is 12M + 4S + 6add + 1*2.
    // https://www.hyperelliptic.org/EFD/g1p/auto-shortw-jacobian.html#addition-add-1998-cmo-2
    // TODO: The newer formula "add-2007-bl" trades one multiplication for one squaring and
    //   additional additions. Only the P-256 field has a dedicated squaring, so it's not clear
    //   if it would be faster.

    const auto& [x1, y1, z1] = p;
    const auto& [x2, y2, z2] = q;

    const auto z1z1 = sqr(z1);
    const auto u1 = x1 * z2z2;
    const auto u2 = x2 * z1z1;
    const auto z1z1z1 = z1 * z1z1;
    const auto s1 = y1 * z2z2z2;
    const auto s2 = y2 * z1z1z1;
    const auto h = u2 - u1;
    const auto r = s2 - s1;

    // Handle point doubling in case p == q, i.e. when u1 == u2 and s1 == s2.
    if (h == 0 && r == 0) [[unlikely]]
        return dbl(p);

    const auto hh = sqr(h);
    const auto hhh = h * hh;
    const auto v = u1 * hh;
    const auto t2 = sqr(r);
    const auto t3 = v + v;
    const auto t4 = t2 - hhh;
    const auto x3 = t4 - t3;
    const auto t5 = v - x3;
    const auto t8 = z2 * h;
    const auto z3 = z1 * t8;
    const auto t6 = s1 * hhh;
    const auto t7 = r * t5;

    // Construct the result in place, as in dbl().
    JacobianPoint<Curve> res;
    res.x = x3;
    res.z = z3;
    res.y = t7 - t6;
    return res;
}

/// Elliptic curve point addition in Jacobian coordinates.
///
/// Computes P ⊕ Q for two points in Jacobian coordinates on the elliptic curve.
/// This procedure handles all inputs (e.g. doubling or points at infinity).
template <typename Curve>
constexpr JacobianPoint<Curve> add(
    const JacobianPoint<Curve>& p, const JacobianPoint<Curve>& q) noexcept
{
    const auto z2z2 = sqr(q.z);
    return add(p, q, z2z2, q.z * z2z2);
}

/// Mixed addition of elliptic curve points.
///
/// Computes P ⊕ Q for a point P in Jacobian coordinates and a point Q in affine coordinates.
/// This procedure handles all inputs (e.g. doubling or points at infinity).
template <typename Curve>
constexpr JacobianPoint<Curve> add(
    const JacobianPoint<Curve>& p, const AffinePoint<Curve>& q) noexcept
{
    if (q == 0)
        return p;
    if (p == 0)
        return JacobianPoint(q);

    // Use the "madd-2004-hmv" formula for curve in Jacobian coordinates.
    // https://www.hyperelliptic.org/EFD/g1p/auto-shortw-jacobian.html#addition-madd-2004-hmv
    // Modified to properly support adding the same point.

    const auto& [x1, y1, z1] = p;
    const auto& [x2, y2] = q;

    const auto z1z1 = sqr(z1);
    const auto u2 = x2 * z1z1;
    const auto z1z1z1 = z1 * z1z1;
    const auto s2 = y2 * z1z1z1;
    const auto h = u2 - x1;
    const auto r = s2 - y1;

    // Handle point doubling in case p == q.
    // p == q (in jacobian coordinates) if and only if x1 == x2 * z1z1 and y1 = y2 * z1z1z1
    if (h == 0 && r == 0) [[unlikely]]
        return dbl(p);

    const auto hh = sqr(h);
    const auto hhh = h * hh;
    const auto v = x1 * hh;
    const auto t1 = sqr(r);
    const auto t2 = v + v;
    const auto t3 = t1 - t2;

    // Construct the result in place, as in dbl().
    JacobianPoint<Curve> res;
    res.x = t3 - hhh;
    res.z = z1 * h;
    const auto t4 = v - res.x;
    const auto t5 = r * t4;
    const auto t6 = y1 * hhh;
    res.y = t5 - t6;
    return res;
}

template <typename Curve>
constexpr JacobianPoint<Curve> dbl(const JacobianPoint<Curve>& p) noexcept
{
    const auto& [x1, y1, z1] = p;

    if constexpr (Curve::A == 0)
    {
        // Use the "dbl-1998-cmo-2" doubling formula with a = 0, 4⋅X1⋅YY as X1⋅(4⋅YY) and 8⋅YY² as
        // 2⋅(2⋅YY)², as for a = −3 below. The "dbl-2009-l" formula takes a squaring instead of the
        // multiplication X1⋅(4⋅YY), but its additions lengthen the critical path.
        // https://www.hyperelliptic.org/EFD/g1p/auto-shortw-jacobian-0.html#doubling-dbl-1998-cmo-2

        const auto xx = sqr(x1);
        const auto yy = sqr(y1);
        const auto alpha = xx + xx + xx;
        const auto t3 = sqr(alpha);
        const auto yy2 = yy + yy;
        const auto yy4 = yy2 + yy2;
        const auto xyy4 = x1 * yy4;
        const auto xyy8 = xyy4 + xyy4;
        // Construct the result in place, each coordinate as soon as it is computed. GCC otherwise
        // copies the coordinates with 16-byte loads which miss the store forwarding.
        JacobianPoint<Curve> r;
        r.x = t3 - xyy8;
        const auto t5 = y1 * z1;
        r.z = t5 + t5;
        const auto t9 = xyy4 - r.x;
        const auto yyyy4 = sqr(yy2);
        const auto yyyy8 = yyyy4 + yyyy4;
        const auto t12 = alpha * t9;
        r.y = t12 - yyyy8;
        return r;
    }
    else if constexpr (Curve::A == Curve::FIELD_PRIME - 3)
    {
        // Use the "dbl-2001-b" doubling formula with fewer additions: Z3 = 2⋅Y1⋅Z1 instead of
        // (Y1+Z1)² − YY − ZZ (a multiplication instead of a squaring and two subtractions),
        // 4⋅X1⋅YY as X1⋅(4⋅YY) and 8⋅YY² as 2⋅(2⋅YY)².
        // https://www.hyperelliptic.org/EFD/g1p/auto-shortw-jacobian-3.html#doubling-dbl-2001-b

        const auto zz = sqr(z1);
        const auto yy = sqr(y1);
        const auto t0 = x1 - zz;
        const auto t1 = x1 + zz;
        const auto t2 = t0 * t1;
        const auto alpha = t2 + t2 + t2;
        const auto t3 = sqr(alpha);
        const auto yy2 = yy + yy;
        const auto yy4 = yy2 + yy2;
        const auto xyy4 = x1 * yy4;
        const auto xyy8 = xyy4 + xyy4;
        // Construct the result in place, as above.
        JacobianPoint<Curve> r;
        r.x = t3 - xyy8;
        const auto t5 = y1 * z1;
        r.z = t5 + t5;
        const auto t9 = xyy4 - r.x;
        const auto yyyy4 = sqr(yy2);
        const auto yyyy8 = yyyy4 + yyyy4;
        const auto t12 = alpha * t9;
        r.y = t12 - yyyy8;
        return r;
    }
    else
    {
        // TODO(c++23): Use fake always-false condition for older compilers.
        static_assert(Curve::A == 0, "unsupported Curve::A value");
    }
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

/// Computes the odd multiples P, 3P, 5P, …, (2N−1)P of a point P in affine coordinates.
///
/// Requires the order of P to be greater than 2N−1. The multiples are computed in Jacobian
/// coordinates and converted to affine coordinates with a single inversion by Montgomery's
/// simultaneous inversion trick: P. L. Montgomery, "Speeding the Pollard and elliptic curve methods
/// of factorization", Mathematics of Computation 48 (1987), §10.3.1.
template <typename Curve, size_t N>
constexpr std::array<AffinePoint<Curve>, N> odd_multiples(const AffinePoint<Curve>& p) noexcept
{
    std::array<JacobianPoint<Curve>, N> m;
    m[0] = JacobianPoint<Curve>{p};
    const auto p2 = dbl(m[0]);
    for (size_t i = 1; i < N; ++i)
        m[i] = add(m[i - 1], p2);

    // The products z₀⋅z₁⋅…⋅zᵢ.
    std::array<typename Curve::Fp, N> zs;
    zs[0] = m[0].z;
    for (size_t i = 1; i < N; ++i)
        zs[i] = zs[i - 1] * m[i].z;

    std::array<AffinePoint<Curve>, N> r;
    r[0] = p;
    auto zs_inv = 1 / zs[N - 1];
    for (size_t i = N - 1; i != 0; --i)
    {
        const auto z_inv = zs_inv * zs[i - 1];
        zs_inv = zs_inv * m[i].z;
        const auto zz_inv = sqr(z_inv);
        r[i] = {m[i].x * zz_inv, m[i].y * (zz_inv * z_inv)};
    }
    return r;
}

/// The odd multiples P, 3P, 5P, …, (2N−1)P of a point P, computed by odd_multiples_co_z().
template <typename Curve, size_t N>
struct CoZOddMultiples
{
    /// The X and Y of the multiples mᵢ = (2i+1)P in Jacobian coordinates.
    std::array<AffinePoint<Curve>, N> xy;

    /// The Z of m₀.
    Curve::Fp z0;

    /// The ratios zr[i] = Z(mᵢ) / Z(mᵢ₋₁) for i ≥ 1.
    std::array<typename Curve::Fp, N> zr;
};

/// Computes the odd multiples P, 3P, 5P, …, (2N−1)P of a point P in affine coordinates as points in
/// Jacobian coordinates, given by their X and Y, the Z of P and the ratios of the Z of consecutive
/// multiples. Requires the order of P to be greater than 2N−1.
///
/// Each multiple is the sum of the previous one and 2P by the co-Z addition of D. Meloni, "New
/// point addition formulae for ECC applications", WAIFI 2007, which also gives 2P with the Z of the
/// sum. https://www.hyperelliptic.org/EFD/g1p/auto-shortw-jacobian-0.html#addition-zadd-2007-m
template <typename Curve, size_t N>
constexpr CoZOddMultiples<Curve, N> odd_multiples_co_z(const AffinePoint<Curve>& p) noexcept
{
    static_assert(N >= 2);
    using FE = Curve::Fp;

    // 2P by the doubling of dbl() with Z1 = 1, so Z3 = 2y. Its 4x⋅y² and 8y⁴ are the X and Y of P
    // with the same Z.
    const auto& [x, y] = p;
    const auto xx = sqr(x);
    const auto yy = sqr(y);
    FE alpha;  // 3x² + a
    if constexpr (Curve::A == 0)
        alpha = xx + xx + xx;
    else
    {
        static_assert(Curve::A == Curve::FIELD_PRIME - 3);
        const auto t = xx - FE::one();
        alpha = t + t + t;
    }
    const auto yy2 = yy + yy;
    const auto yy4 = yy2 + yy2;
    const auto xyy4 = x * yy4;
    const auto xyy8 = xyy4 + xyy4;
    const auto yyyy4 = sqr(yy2);
    const auto yyyy8 = yyyy4 + yyyy4;
    CoZOddMultiples<Curve, N> res;
    auto& m = res.xy;
    m[0] = {xyy4, yyyy8};
    res.z0 = y + y;
    AffinePoint<Curve> p2;
    p2.x = sqr(alpha) - xyy8;
    p2.y = alpha * (xyy4 - p2.x) - yyyy8;

    // m[i] = 2P + m[i−1], and 2P updated to Z(m[i]).
    for (size_t i = 1; i < N; ++i)
    {
        const auto& [x1, y1] = p2;
        const auto& [x2, y2] = m[i - 1];
        const auto h = x2 - x1;
        assert(h != 0);
        const auto a = sqr(h);
        const auto b = x1 * a;
        const auto c = x2 * a;
        const auto r = y2 - y1;
        const auto x3 = sqr(r) - b - c;
        const auto y1hhh = y1 * (c - b);
        m[i] = {x3, r * (b - x3) - y1hhh};
        p2 = {b, y1hhh};
        res.zr[i] = h;
    }
    return res;
}

/// Computes the odd multiples P, 3P, 5P, …, (2N−1)P of a point P in affine coordinates as points
/// (Xᵢ, Yᵢ, Z) in Jacobian coordinates with a common Z. Returns the (Xᵢ, Yᵢ) and Z.
///
/// On a curve y² = x³ + b, the (Xᵢ, Yᵢ) are affine points of the curve y² = x³ + b⋅Z⁶, their image
/// under the isomorphism (x, y) ↦ (x⋅Z², y⋅Z³). The formulas in Jacobian coordinates do not depend
/// on b, so a computation with them as affine points gives the point (X, Y, Z′) of that curve,
/// which is the point (X, Y, Z′⋅Z) of the curve y² = x³ + b. Unlike odd_multiples(), this takes no
/// inversion. Requires the order of P to be greater than 2N−1.
template <typename Curve, size_t N>
constexpr std::pair<std::array<AffinePoint<Curve>, N>, typename Curve::Fp> odd_multiples_common_z(
    const AffinePoint<Curve>& p) noexcept
{
    static_assert(Curve::A == 0);
    auto [m, z0, zr] = odd_multiples_co_z<Curve, N>(p);

    // Bring each m[i] to Z(m[N−1]) with the ratio s = zr[i+1]⋯zr[N−1]: (X⋅s², Y⋅s³).
    auto s = zr[N - 1];
    for (size_t i = N - 1; i-- != 0;)
    {
        const auto ss = sqr(s);
        m[i] = {m[i].x * ss, m[i].y * (ss * s)};
        if (i != 0)
            s = s * zr[i];
    }
    return {m, z0 * s};
}

/// The type of the digits of the width-W NAF (see wnaf()): the smallest signed type that holds
/// every digit d, |d| < 2ᵂ⁻¹.
template <int W>
using WnafDigit = std::conditional_t<W <= 8, int8_t, int16_t>;

/// Computes the width-W NAF of k: the digits dᵢ, least significant first, such that k = Σdᵢ⋅2ⁱ,
/// every non-zero digit is odd with |dᵢ| < 2ᵂ⁻¹, and of any W consecutive digits at most one is
/// non-zero. Requires k < 2ᴺ − 2ᵂ⁻¹ for the N-bit UIntT.
///
/// Algorithm 3.35 from D. Hankerson, A. Menezes, S. Vanstone, "Guide to Elliptic Curve
/// Cryptography", Springer 2004.
template <int W, typename UIntT>
constexpr std::array<WnafDigit<W>, UIntT::num_bits + 1> wnaf(UIntT k) noexcept
{
    static_assert(W >= 2 && W <= 16);
    std::array<WnafDigit<W>, UIntT::num_bits + 1> digits{};
    for (size_t i = 0; k != 0; i += W, k >>= W)
    {
        // Skip the zero digits of even k.
        const auto zeros = intx::ctz(k);
        i += zeros;
        k >>= zeros;

        // The digit is k mods 2ᵂ: the residue of k modulo 2ᵂ in [−2ᵂ⁻¹, 2ᵂ⁻¹).
        auto d = static_cast<int>(k[0] % (uint64_t{1} << W));
        if (d >= 1 << (W - 1))
            d -= 1 << W;
        digits[i] = static_cast<WnafDigit<W>>(d);
        if (d < 0)
            k += static_cast<uint64_t>(-d);
        else
            k -= static_cast<uint64_t>(d);
        // Now k is divisible by 2ᵂ, so the next W − 1 digits are 0.
    }
    return digits;
}

/// Returns the point p as a point of Curve. The type T is AffinePoint of Curve or of another curve
/// type with the same field element representation.
template <typename Curve, typename T>
constexpr decltype(auto) as_point(const T& p) noexcept
{
    if constexpr (std::is_same_v<T, AffinePoint<Curve>>)
        return (p);
    else
        return std::bit_cast<AffinePoint<Curve>>(p);
}

/// Computes multi-scalar multiplication of u×P ⊕ v×Q, given the odd multiples P, 3P, …, (2N−1)P
/// (see odd_multiples()) as the points T (see as_point()). Requires Q not to be the point at
/// infinity.
///
/// Not constant-time. See mul() for details.
/// The implementation is the interleaving method with the width-w NAFs of u and v: Algorithm 3.51
/// from D. Hankerson, A. Menezes, S. Vanstone, "Guide to Elliptic Curve Cryptography",
/// Springer 2004. The width for u follows from N; the width for v is 6, with the odd multiples of Q
/// computed here by co-Z additions (see odd_multiples_co_z()).
template <typename Curve, typename T, size_t N>
JacobianPoint<Curve> msm(const typename Curve::uint_type& u, const std::array<T, N>& p_multiples,
    const typename Curve::uint_type& v, const AffinePoint<Curve>& q) noexcept
{
    static constexpr int WP = std::bit_width(N) + 1;
    static_assert(N == size_t{1} << (WP - 2));
    static constexpr int WQ = 6;

    // The odd multiples of Q in the Chudnovsky coordinates: Jacobian with Z² and Z³.
    static constexpr size_t NQ = size_t{1} << (WQ - 2);
    using FE = Curve::Fp;
    struct ChudnovskyPoint
    {
        JacobianPoint<Curve> p;
        FE zz;
        FE zzz;
    };
    assert(q != 0);
    const auto [xy, z0, zr] = odd_multiples_co_z<Curve, NQ>(q);
    std::array<ChudnovskyPoint, NQ> q_multiples;
    auto z = z0;
    for (size_t i = 0; i < NQ; ++i)
    {
        if (i != 0)
            z = z * zr[i];
        const auto zz = sqr(z);
        q_multiples[i] = {{xy[i].x, xy[i].y, z}, zz, zz * z};
    }

    const auto u_naf = wnaf<WP>(u);
    const auto v_naf = wnaf<WQ>(v);

    auto i = u_naf.size();
    while (i != 0 && u_naf[i - 1] == 0 && v_naf[i - 1] == 0)
        --i;

    // Every point operation constructs its result in the other of two buffers. Assigning the result
    // to the input would copy the point with 16-byte loads which miss the store forwarding.
    JacobianPoint<Curve> buffers[2];
    auto* r = &buffers[0];
    auto* next = &buffers[1];
    const auto update = [&](const auto& op) {
        ::new (static_cast<void*>(next)) JacobianPoint<Curve>(op(*r));
        std::swap(r, next);
    };

    for (; i != 0; --i)
    {
        update([](const auto& p) { return dbl(p); });

        if (const auto d = v_naf[i - 1]; d > 0)
        {
            const auto& m = q_multiples[static_cast<size_t>(d / 2)];
            update([&](const auto& p) { return add(p, m.p, m.zz, m.zzz); });
        }
        else if (d < 0)
        {
            const auto& m = q_multiples[static_cast<size_t>(-d / 2)];
            update([&](const auto& p) { return add(p, -m.p, m.zz, m.zzz); });
        }

        if (const auto d = u_naf[i - 1]; d > 0)
            update([&](const auto& p) {
                return add(p, as_point<Curve>(p_multiples[static_cast<size_t>(d / 2)]));
            });
        else if (d < 0)
            update([&](const auto& p) {
                return add(p, -as_point<Curve>(p_multiples[static_cast<size_t>(-d / 2)]));
            });
    }
    return *r;
}

/// Computes multi-scalar multiplication of u×P ⊕ v×Q, given the odd multiples P, 3P, …, (2N−1)P
/// and Q, 3Q, …, (2N−1)Q (see odd_multiples()).
///
/// Not constant-time. See mul() for details.
/// The implementation is the interleaving method of the msm() above, with the widths for u and v
/// following from N.
template <typename Curve, size_t N>
JacobianPoint<Curve> msm(const typename Curve::uint_type& u,
    const std::array<AffinePoint<Curve>, N>& p_multiples, const typename Curve::uint_type& v,
    const std::array<AffinePoint<Curve>, N>& q_multiples) noexcept
{
    static constexpr int W = std::bit_width(N) + 1;
    static_assert(N == size_t{1} << (W - 2));

    const auto u_naf = wnaf<W>(u);
    const auto v_naf = wnaf<W>(v);

    auto i = u_naf.size();
    while (i != 0 && u_naf[i - 1] == 0 && v_naf[i - 1] == 0)
        --i;

    // Every point operation constructs its result in the other of two buffers, as in the msm()
    // above.
    JacobianPoint<Curve> buffers[2];
    auto* r = &buffers[0];
    auto* next = &buffers[1];
    const auto update = [&](const auto& op) {
        ::new (static_cast<void*>(next)) JacobianPoint<Curve>(op(*r));
        std::swap(r, next);
    };
    const auto add_multiple = [&](const std::array<AffinePoint<Curve>, N>& multiples, int d) {
        if (d > 0)
            update([&](const auto& a) { return add(a, multiples[static_cast<size_t>(d / 2)]); });
        else if (d < 0)
            update([&](const auto& a) { return add(a, -multiples[static_cast<size_t>(-d / 2)]); });
    };

    for (; i != 0; --i)
    {
        update([](const auto& a) { return dbl(a); });
        add_multiple(q_multiples, v_naf[i - 1]);
        add_multiple(p_multiples, u_naf[i - 1]);
    }
    return *r;
}

template <typename UIntT>
struct SignedScalar
{
    bool sign = false;  // The sign of the scalar: false = positive, true = negative.
    UIntT value;
};


/// Verifies k ≡ k₁ + k₂·λ (mod N) and checks that k₁ and k₂ are "short" scalars.
template <typename Curve>
[[maybe_unused, nodiscard]] bool verify_scalar_decomposition(const typename Curve::uint_type& k,
    const SignedScalar<typename Curve::uint_type>& k1,
    const SignedScalar<typename Curve::uint_type>& k2) noexcept
{
    // Verify k ≡ k₁ + k₂·λ (mod N).
    {
        static constexpr ModArith N{Curve::ORDER};
        auto r_k1 = N.to_internal(k1.value);
        if (k1.sign)
            r_k1 = N.sub(0, r_k1);
        auto r_k2 = N.to_internal(k2.value);
        if (k2.sign)
            r_k2 = N.sub(0, r_k2);

        const auto r_k = N.to_internal(k);

        const auto right = N.add(r_k1, N.mul(r_k2, N.to_internal(Curve::LAMBDA)));
        if (r_k != right)
            return false;
    }

    // Verify for u = (k₁, k₂) that ‖u‖ <= max(‖v₁‖, ‖v₂‖).
    {
        static constexpr auto V1_NORM_SQUARED =
            Curve::X1 * Curve::X1 + Curve::MINUS_Y1 * Curve::MINUS_Y1;
        static constexpr auto V2_NORM_SQUARED = Curve::X2 * Curve::X2 + Curve::Y2 * Curve::Y2;
        static constexpr auto MAX_NORM_SQUARED = std::max(V1_NORM_SQUARED, V2_NORM_SQUARED);
        const auto u_norm_squared = k1.value * k1.value + k2.value * k2.value;
        return u_norm_squared <= MAX_NORM_SQUARED;
    }
}

/// Decomposes a scalar k into "short" scalars k₁ and k₂ such that k₁ + k₂·λ ≡ k (mod N).
///
/// This decomposition allows more efficient scalar multiplication by using the multi-scalar
/// multiplication (MSM) and the GLV endomorphism.
/// The endomorphism ϕ: E → E defined as (x,y) → (βx,y) with eigenvalue λ allows computing
/// [λ](x,y) = (βx,y) with only one multiplication in 𝔽ₚ instead of a full scalar multiplication.
///
/// Moreover, to compute the short scalars k₁ and k₂, we need linearly independent short vectors
/// (v₁=(x₁,y₁), v₂=(x₂,y₂)) such that f(v₁) = f(v₂) = 0,
/// where f: ℤ×ℤ → ℤₙ is defined as (x,y) → (x + y·λ), where λ² + λ ≡ -1 mod N.
///
/// See https://www.iacr.org/archive/crypto2001/21390189.pdf for details.
///
/// The Curve type must provide the endomorphism parameters: LAMBDA, BETA, X1, MINUS_Y1, X2, Y2.
template <typename Curve>
std::array<SignedScalar<typename Curve::uint_type>, 2> decompose(
    const typename Curve::uint_type& k) noexcept
{
    using UIntT = Curve::uint_type;

    // Validate the provided setup parameters.
    // λ² + λ ≡ -1 mod n
    static_assert((umul(Curve::LAMBDA, Curve::LAMBDA) + Curve::LAMBDA + 1) % Curve::ORDER == 0);
    // f: (x, y) → (x + λy) mod N
    // f(v₁) = 0
    static_assert(
        (Curve::X1 + umul(Curve::ORDER - Curve::MINUS_Y1, Curve::LAMBDA)) % Curve::ORDER == 0);
    // f(v₂) = 0
    static_assert((Curve::X2 + umul(Curve::Y2, Curve::LAMBDA)) % Curve::ORDER == 0);

    static constexpr auto round_div = [](const auto& a) noexcept {
        // DET is the (v₁, v₂) matrix determinant.
        static constexpr auto WIDE_DET =
            umul(Curve::X1, Curve::Y2) + umul(Curve::X2, Curve::MINUS_Y1);
        static_assert(WIDE_DET <= std::numeric_limits<UIntT>::max());
        static constexpr auto DET = static_cast<UIntT>(WIDE_DET);
        static constexpr auto HALF_DET = DET / 2;

        const auto [wide_q, r] = udivrem(a, DET);
        // Division reduces the quotient enough to fit into a single uint.
        // This can be shown at compile-time by inspecting the DET and Y2/-Y1 values.
        assert(wide_q < std::numeric_limits<UIntT>::max());
        const auto q = static_cast<UIntT>(wide_q);
        return q + (r > HALF_DET);  // Round to nearest.
    };

    // Solve a system of two equations using Cramer method.
    // ⎡X1 X2⎤ * ⎡b1⎤ = ⎡k⎤
    // ⎣Y1 Y2⎦   ⎣b2⎦   ⎣0⎦
    // and then approximate to the nearest integers:
    // b1 = ⌊ Y2·k ÷ DET⌉
    // b2 = ⌊-Y1·k ÷ DET⌉
    const auto b1 = round_div(umul(k, Curve::Y2));
    const auto b2 = round_div(umul(k, Curve::MINUS_Y1));

    // k1 = k - (x1*b1 + x2*b2)
    const auto x1b1_x2b2 = umul(b1, Curve::X1) + umul(b2, Curve::X2);
    const auto [wide_k1, k1_is_neg] = subc(decltype(x1b1_x2b2){k}, x1b1_x2b2);
    const auto k1_abs = k1_is_neg ? -static_cast<UIntT>(wide_k1) : static_cast<UIntT>(wide_k1);

    // k2 = 0 - (y1*b1 + y2*b2)
    const auto [wide_k2, k2_is_neg] = subc(umul(b1, Curve::MINUS_Y1), umul(b2, Curve::Y2));
    const auto k2_abs = k2_is_neg ? -static_cast<UIntT>(wide_k2) : static_cast<UIntT>(wide_k2);

    const SignedScalar k1{k1_is_neg, k1_abs};
    const SignedScalar k2{k2_is_neg, k2_abs};
    assert(verify_scalar_decomposition<Curve>(k, k1, k2));
    return {k1, k2};
}

/// Computes the width-W NAF of a signed scalar (see wnaf()).
template <int W, typename UIntT>
constexpr std::array<WnafDigit<W>, UIntT::num_bits + 1> wnaf(const SignedScalar<UIntT>& k) noexcept
{
    auto digits = wnaf<W>(k.value);
    if (k.sign)
    {
        for (auto& d : digits)
            d = static_cast<WnafDigit<W>>(-d);
    }
    return digits;
}

/// Computes multi-scalar multiplication of u×P ⊕ v×Q on a curve with the endomorphism
/// φ: (x, y) ↦ (βx, y), given the odd multiples P, 3P, …, (2N−1)P as the points T (see
/// as_point()). Requires Q not to be the point at infinity.
///
/// Not constant-time. See mul() for details.
/// The scalars are decomposed into k₁ + k₂⋅λ (see decompose()), so that the interleaving method of
/// the msm() runs over half of the bits for P, φ(P), Q and φ(Q). It runs on the curve of the odd
/// multiples of Q with a common Z (see odd_multiples_common_z()).
template <typename Curve, typename T, size_t N>
    requires requires { Curve::BETA; }
JacobianPoint<Curve> msm(const typename Curve::uint_type& u, const std::array<T, N>& p_multiples,
    const typename Curve::uint_type& v, const AffinePoint<Curve>& q) noexcept
{
    static constexpr int WP = std::bit_width(N) + 1;
    static_assert(N == size_t{1} << (WP - 2));
    static constexpr int WQ = 5;

    // The odd multiples of Q and φ(Q) with the common Z coordinate z. φ commutes with the
    // isomorphism of odd_multiples_common_z(), which maps the multiples of P to (x⋅z², y⋅z³).
    static constexpr size_t NQ = size_t{1} << (WQ - 2);
    using FE = Curve::Fp;
    assert(q != 0);
    const auto [q_multiples, z] = odd_multiples_common_z<Curve, NQ>(q);
    static constexpr auto BETA = std::bit_cast<FE>(Curve::BETA);
    std::array<AffinePoint<Curve>, NQ> q_endo_multiples;
    for (size_t i = 0; i < NQ; ++i)
        q_endo_multiples[i] = {BETA * q_multiples[i].x, q_multiples[i].y};
    const auto zz = sqr(z);
    const auto zzz = zz * z;

    const auto [u1, u2] = decompose<Curve>(u);
    const auto [v1, v2] = decompose<Curve>(v);
    const auto u1_naf = wnaf<WP>(u1);
    const auto u2_naf = wnaf<WP>(u2);
    const auto v1_naf = wnaf<WQ>(v1);
    const auto v2_naf = wnaf<WQ>(v2);

    auto i = u1_naf.size();
    while (i != 0 && u1_naf[i - 1] == 0 && u2_naf[i - 1] == 0 && v1_naf[i - 1] == 0 &&
           v2_naf[i - 1] == 0)
        --i;

    // Every point operation constructs its result in the other of two buffers, as in the msm()
    // above.
    JacobianPoint<Curve> buffers[2];
    auto* r = &buffers[0];
    auto* next = &buffers[1];
    const auto update = [&](const auto& op) {
        ::new (static_cast<void*>(next)) JacobianPoint<Curve>(op(*r));
        std::swap(r, next);
    };
    const auto add_q_multiple = [&](const std::array<AffinePoint<Curve>, NQ>& multiples, int d) {
        if (d > 0)
            update([&](const auto& a) { return add(a, multiples[static_cast<size_t>(d / 2)]); });
        else if (d < 0)
            update([&](const auto& a) { return add(a, -multiples[static_cast<size_t>(-d / 2)]); });
    };
    // The multiples of P and φ(P) mapped to the curve of the multiples of Q: (x, y) from the table
    // maps to (x⋅s, y⋅z³), with s = z² for P and s = β⋅z² for φ(P), whose multiples are (βx, y).
    const auto beta_zz = BETA * zz;
    const auto add_p_multiple = [&](const FE& s, int d) {
        const auto map = [&](const AffinePoint<Curve>& m) {
            return AffinePoint<Curve>{m.x * s, m.y * zzz};
        };
        if (d > 0)
            update([&](const auto& a) {
                return add(a, map(as_point<Curve>(p_multiples[static_cast<size_t>(d / 2)])));
            });
        else if (d < 0)
            update([&](const auto& a) {
                return add(a, map(-as_point<Curve>(p_multiples[static_cast<size_t>(-d / 2)])));
            });
    };

    for (; i != 0; --i)
    {
        update([](const auto& a) { return dbl(a); });
        add_q_multiple(q_multiples, v1_naf[i - 1]);
        add_q_multiple(q_endo_multiples, v2_naf[i - 1]);
        add_p_multiple(zz, u1_naf[i - 1]);
        add_p_multiple(beta_zz, u2_naf[i - 1]);
    }
    r->z = r->z * z;
    return *r;
}

}  // namespace evmone::crypto::ecc
