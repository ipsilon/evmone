// evmone: Fast Ethereum Virtual Machine implementation
// Copyright 2024 The evmone Authors.
// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "fields.hpp"

namespace evmone::crypto::bn254
{
/// Defines coefficients needed for fast Frobenius endomorphism computation.
/// For more ref see https://eprint.iacr.org/2010/354.pdf 3.2 Frobenius Operator.
template <typename F>
inline constexpr std::array<std::array<Fq2T<F>, 5>, 3> FROBENIUS_COEFFS = {{
    {{
        {0x1284b71c2865a7dfe8b99fdd76e68b605c521e08292f2176d60b35dadcc9e470_u256,
            0x246996f3b4fae7e6a6327cfe12150b8e747992778eeec7e5ca5cf05f80f362ac_u256},
        {0x2fb347984f7911f74c0bec3cf559b143b78cc310c2c3330c99e39557176f553d_u256,
            0x16c9e55061ebae204ba4cc8bd75a079432ae2a1d0b7c9dce1665d51c640fcba2_u256},
        {0x63cf305489af5dcdc5ec698b6e2f9b9dbaae0eda9c95998dc54014671a0135a_u256,
            0x7c03cbcac41049a0704b5a7ec796f2b21807dc98fa25bd282d37f632623b0e3_u256},
        {0x5b54f5e64eea80180f3c0b75a181e84d33365f7be94ec72848a1f55921ea762_u256,
            0x2c145edbe7fd8aee9f3a80b03b0b1c923685d2ea1bdec763c13b4711cd2b8126_u256},
        {0x183c1e74f798649e93a3661a4353ff4425c459b55aa1bd32ea2c810eab7692f_u256,
            0x12acf2ca76fd0675a27fb246c7729f7db080cb99678e2ac024c6b8ee6e0c2c4b_u256},
    }},
    {{
        {0x30644e72e131a0295e6dd9e7e0acccb0c28f069fbb966e3de4bd44e5607cfd49_u256, 0_u256},
        {0x30644e72e131a0295e6dd9e7e0acccb0c28f069fbb966e3de4bd44e5607cfd48_u256, 0_u256},
        {0x30644e72e131a029b85045b68181585d97816a916871ca8d3c208c16d87cfd46_u256, 0_u256},
        {0x000000000000000059e26bcea0d48bacd4f263f1acdb5c4f5763473177fffffe_u256, 0_u256},
        {0x000000000000000059e26bcea0d48bacd4f263f1acdb5c4f5763473177ffffff_u256, 0_u256},
    }},
    {{
        {0x19dc81cfcc82e4bbefe9608cd0acaa90894cb38dbe55d24ae86f7d391ed4a67f_u256,
            0xabf8b60be77d7306cbeee33576139d7f03a5e397d439ec7694aa2bf4c0c101_u256},
        {0x856e078b755ef0abaff1c77959f25ac805ffd3d5d6942d37b746ee87bdcfb6d_u256,
            0x4f1de41b3d1766fa9f30e6dec26094f0fdf31bf98ff2631380cab2baaa586de_u256},
        {0x2a275b6d9896aa4cdbf17f1dca9e5ea3bbd689a3bea870f45fcc8ad066dce9ed_u256,
            0x28a411b634f09b8fb14b900e9507e9327600ecc7d8cf6ebab94d0cb3b2594c64_u256},
        {0xbc58c6611c08dab19bee0f7b5b2444ee633094575b06bcb0e1a92bc3ccbf066_u256,
            0x23d5e999e1910a12feb0f6ef0cd21d04a44a9e08737f96e55fe3ed9d730c239f_u256},
        {0x13c49044952c0905711699fa3b4d3f692ed68098967c84a5ebde847076261b43_u256,
            0x16db366a59b1dd0b9fb1b2282a48633d3e2ddaea200280211f25041384282499_u256},
    }},
}};

/// Verifies that affine point over Fq^2 field is on the twisted curve.
template <typename F>
constexpr bool is_on_twisted_curve(const ecc::AffinePoint<E2T<F>>& p) noexcept
{
    const auto x3 = p.x * p.x * p.x;
    const auto y2 = p.y * p.y;

    return y2 == x3 + E2T<F>::B;
}

// Frobenius endomorphism related functions are implemented based on
// https://hackmd.io/@jpw/bn254#mathbb-G_2-membership-check-using-efficient-endomorphism
// and
// https://eprint.iacr.org/2010/354.pdf 3.2 Frobenius Operator

/// Computes Frobenius endomorphism of point `p` in Jacobian coordinates from twisted curve
/// over Fq2 extended field.
/// This specialisation computes Frobenius and Frobenius^3
/// TODO: add reference that it's exactly the same as untwist->frobenius->twist
template <int P, typename F>
constexpr ecc::JacobianPoint<E2T<F>> endomorphism(const ecc::JacobianPoint<E2T<F>>& p) noexcept
    requires(P == 1 || P == 3)
{
    return {
        p.x.conjugate() * FROBENIUS_COEFFS<F>[P - 1][1],
        p.y.conjugate() * FROBENIUS_COEFFS<F>[P - 1][2],
        p.z.conjugate(),
    };
}

/// Computes Frobenius endomorphism of point `p` in Jacobian coordinates from twisted curve
/// over Fq^2 extended field.
/// This specialisation computes Frobenius^2
template <int P, typename F>
constexpr ecc::JacobianPoint<E2T<F>> endomorphism(const ecc::JacobianPoint<E2T<F>>& p) noexcept
    requires(P == 2)
{
    return {
        p.x * FROBENIUS_COEFFS<F>[1][1],
        p.y * FROBENIUS_COEFFS<F>[1][2],
        p.z,
    };
}

/// Computes Frobenius endomorphism of point `p` in affine coordinates from twisted curve
/// over Fq^2 extended field.
/// This specialisation computes Frobenius and Frobenius^3
template <int P, typename F>
constexpr ecc::AffinePoint<E2T<F>> endomorphism(const ecc::AffinePoint<E2T<F>>& p) noexcept
    requires(P == 1 || P == 3)
{
    return {
        p.x.conjugate() * FROBENIUS_COEFFS<F>[P - 1][1],
        p.y.conjugate() * FROBENIUS_COEFFS<F>[P - 1][2],
    };
}

/// Computes Frobenius endomorphism of point `p` in affine coordinates from twisted curve
/// over Fq^2 extended field.
/// This specialisation computes Frobenius^2
template <int P, typename F>
constexpr ecc::AffinePoint<E2T<F>> endomorphism(const ecc::AffinePoint<E2T<F>>& p) noexcept
    requires(P == 2)
{
    return {
        p.x * FROBENIUS_COEFFS<F>[1][1],
        p.y * FROBENIUS_COEFFS<F>[1][2],
    };
}

/// Computes Frobenius endomorphism for Fq12 field member values
/// This specialisation computes Frobenius and Frobenius^3
template <int P, typename F>
constexpr Fq12T<F> endomorphism(const Fq12T<F>& f) noexcept
    requires(P == 1 || P == 3)
{
    return {
        Fq6T<F>{
            f[0][0].conjugate(),
            f[0][1].conjugate() * FROBENIUS_COEFFS<F>[P - 1][1],
            f[0][2].conjugate() * FROBENIUS_COEFFS<F>[P - 1][3],
        },
        Fq6T<F>{
            f[1][0].conjugate() * FROBENIUS_COEFFS<F>[P - 1][0],
            f[1][1].conjugate() * FROBENIUS_COEFFS<F>[P - 1][2],
            f[1][2].conjugate() * FROBENIUS_COEFFS<F>[P - 1][4],
        },
    };
}

/// Computes Frobenius operator for Fq12 field member values
/// This specialization computes Frobenius^2
template <int P, typename F>
constexpr Fq12T<F> endomorphism(const Fq12T<F>& f) noexcept
    requires(P == 2)
{
    return {
        Fq6T<F>{
            f[0][0],
            f[0][1] * FROBENIUS_COEFFS<F>[1][1],
            f[0][2] * FROBENIUS_COEFFS<F>[1][3],
        },
        Fq6T<F>{
            f[1][0] * FROBENIUS_COEFFS<F>[1][0],
            f[1][1] * FROBENIUS_COEFFS<F>[1][2],
            f[1][2] * FROBENIUS_COEFFS<F>[1][4],
        },
    };
}

/// Applies `sqr` to `a` N times.
template <int N, typename T, typename SqrFn>
constexpr T n_sqr(const T& a, SqrFn sqr) noexcept
{
    static_assert(N > 0);
    auto r = sqr(a);
    for (int i = 1; i < N; ++i)
        r = sqr(r);

    return r;
}

struct X_t
{};

/// The curve seed X = 4965661367192848881.
inline constexpr X_t X;

/// Raises `a` to the power of X, with `sqr` squaring a value, `mul` multiplying two of them and
/// `inv` inverting one. The method is the window NAF method of the width 4: Algorithm 3.36 from
/// D. Hankerson, A. Menezes, S. Vanstone, "Guide to Elliptic Curve Cryptography", Springer 2004.
template <typename T, typename SqrFn, typename MulFn, typename InvFn>
constexpr T pow_by_X(const T& a, SqrFn sqr, MulFn mul, InvFn inv) noexcept
{
    // The width-4 NAF of X is 1, 0, 0, 0, 0, 0, 5, then the digits −3, 3, 5, −5, −3, 1, 5, 7, −7,
    // 5, −1, 1, each after 4 to 7 zeros. Unlike in the method, the leading 69 is a^8 squared
    // 3 times, times a^5, which trades 3 squarings for a multiplication. In all: 60 squarings,
    // 17 multiplications and 5 inversions.
    const auto a2 = sqr(a);
    const auto a3 = mul(a, a2);
    const auto a5 = mul(a2, a3);
    const auto a7 = mul(a2, a5);
    auto r = mul(n_sqr<3>(mul(a, a7), sqr), a5);
    r = mul(n_sqr<5>(r, sqr), inv(a3));
    r = mul(n_sqr<4>(r, sqr), a3);
    r = mul(n_sqr<5>(r, sqr), a5);
    r = mul(n_sqr<4>(r, sqr), inv(a5));
    r = mul(n_sqr<4>(r, sqr), inv(a3));
    r = mul(n_sqr<4>(r, sqr), a);
    r = mul(n_sqr<5>(r, sqr), a5);
    r = mul(n_sqr<5>(r, sqr), a7);
    r = mul(n_sqr<4>(r, sqr), inv(a7));
    r = mul(n_sqr<7>(r, sqr), a5);
    r = mul(n_sqr<5>(r, sqr), inv(a));
    return mul(n_sqr<4>(r, sqr), a);
}

/// Multiplies the point `a` by X.
template <typename F>
constexpr ecc::JacobianPoint<E2T<F>> operator*(const ecc::JacobianPoint<E2T<F>>& a, X_t) noexcept
{
    return pow_by_X(
        a, [](const auto& p) { return dbl(p); },
        [](const auto& p, const auto& q) { return add(p, q); }, [](const auto& p) { return -p; });
}

/// Checks that point `p_aff` is in proper subgroup of points from twisted curve over Fq2 field.
/// For more details see https://eprint.iacr.org/2022/348.pdf Example 1 from 3.1.2 Examples
template <typename F>
constexpr bool g2_subgroup_check(const ecc::AffinePoint<E2T<F>>& p_aff) noexcept
{
    const auto p = ecc::JacobianPoint<E2T<F>>{p_aff};

    const auto px = p * X;
    const auto px1 = add(px, p);
    const auto _2px = dbl(px);

    const auto e_px = endomorphism<1>(px);
    const auto ee_px = endomorphism<2>(px);
    const auto eee_2px = endomorphism<3>(_2px);

    const auto l = add(add(px1, e_px), ee_px);

    return l == eee_2px;
}

/// The coefficients of a line of the Miller loop. Its value at a point (x, y) of the curve is
/// the sparse 𝔽q¹² element (t0·y, 0, 0) + (t1·x, t2, 0)·w, up to a factor in 𝔽q² that the final
/// exponentiation removes.
/// For more details see https://notes.ethereum.org/@ipsilon/Hkn2a2qk0
template <typename F>
struct Line
{
    Fq2T<F> t0;
    Fq2T<F> t1;
    Fq2T<F> t2;
};

/// A point of the twisted curve in homogeneous projective coordinates (x, y, z), representing
/// the affine point (x/z, y/z).
template <typename F>
struct ProjPoint
{
    Fq2T<F> x;
    Fq2T<F> y;
    Fq2T<F> z;

    constexpr explicit ProjPoint(const ecc::AffinePoint<E2T<F>>& p) noexcept
      : x{p.x}, y{p.y}, z{Fq2T<F>::one()}
    {}
    constexpr ProjPoint(const Fq2T<F>& x_, const Fq2T<F>& y_, const Fq2T<F>& z_) noexcept
      : x{x_}, y{y_}, z{z_}
    {}
};

/// Doubles the point T on the twisted curve and returns the line tangent to the untwisted T
/// (Aranha et al., ePrint 2010/526, formula (2)).
template <typename F>
constexpr Line<F> dbl_with_line(ProjPoint<F>& T) noexcept
{
    const auto& [x, y, z] = T;

    const auto xy = x * y;
    const auto b = y * y;
    const auto c = z * z;
    const auto e = E2T<F>::B * (c + c + c);  // 3b'z²
    const auto f = e + e + e;                // 9b'z²
    const auto y_plus_z = y + z;
    const auto h = y_plus_z * y_plus_z - (b + c);  // 2yz
    const auto j = x * x;
    const auto g = b + f;
    const auto ee = e * e;
    const auto ee2 = ee + ee;
    const auto ee4 = ee2 + ee2;
    const auto bh = b * h;
    const auto bh2 = bh + bh;

    // The paper's 2T is scaled by 4 to avoid its halvings of x·y and y² + 9b'z².
    const Line<F> line{-h, j + j + j, e - b};
    T = {(xy + xy) * (b - f), g * g - (ee4 + ee4 + ee4), bh2 + bh2};
    return line;
}

/// The line through the untwisted points T and Q, with the terms θ = T.y − Q.y·T.z and
/// λ = T.x − Q.x·T.z that the addition T + Q needs as well.
template <typename F>
struct AdditionLine
{
    Line<F> line;
    Fq2T<F> theta;
    Fq2T<F> lambda;
};

/// Computes the AdditionLine of the points T and Q (Aranha et al., ePrint 2010/526,
/// Algorithm 12). Requires T ≠ ±Q.
template <typename F>
[[gnu::always_inline]] constexpr AdditionLine<F> addition_line(
    const ProjPoint<F>& T, const ecc::AffinePoint<E2T<F>>& Q) noexcept
{
    const auto& [x1, y1, z1] = T;
    const auto& [x2, y2] = Q;

    const auto theta = y1 - y2 * z1;
    const auto lambda = x1 - x2 * z1;

    // T ≠ ±Q is an invariant of the Miller loop: T = [m]Q with 1 < m < r for Q of the prime
    // order r. Otherwise λ = 0 gives the zero line and the pairing check silently fails.
    assert(lambda != Fq2T<F>{});

    return {{lambda, -theta, theta * x2 - lambda * y2}, theta, lambda};
}

/// Returns the line through the untwisted points T and Q.
template <typename F>
constexpr Line<F> line_through(const ProjPoint<F>& T, const ecc::AffinePoint<E2T<F>>& Q) noexcept
{
    return addition_line(T, Q).line;
}

/// Adds the affine point Q to the point T on the twisted curve and returns the line through
/// the untwisted T and Q (Aranha et al., ePrint 2010/526, Algorithm 12).
template <typename F>
constexpr Line<F> add_with_line(ProjPoint<F>& T, const ecc::AffinePoint<E2T<F>>& Q) noexcept
{
    const auto& [x1, y1, z1] = T;
    const auto [line, theta, lambda] = addition_line(T, Q);

    const auto c = theta * theta;
    const auto d = lambda * lambda;
    const auto e = lambda * d;  // λ³
    const auto g = x1 * d;
    const auto h = e + z1 * c - (g + g);

    T = {lambda * h, theta * (g - h) - y1 * e, z1 * e};
    return line;
}

/// Computes f^2 for f in Fq12. For more ref https://eprint.iacr.org/2010/354.pdf Algorithm 22
template <typename F>
[[nodiscard]] constexpr Fq12T<F> square(const Fq12T<F>& f) noexcept
{
    // (a0 + a1·w)² = (a0² + γ·a1²) + 2·a0·a1·w, where γ = w² = v,
    // and a0² + γ·a1² = (a0 − a1)·(a0 − γ·a1) + a0·a1 + γ·a0·a1.
    const auto& [a0, a1] = f;
    const auto a0_minus_a1 = a0 - a1;
    const auto a0_minus_gamma_a1 = a0 - GAMMA * a1;
    const auto a0a1 = a0 * a1;
    const auto c0 = a0_minus_a1 * a0_minus_gamma_a1 + a0a1 + GAMMA * a0a1;
    const auto c1 = a0a1 + a0a1;
    return {c0, c1};
}

/// Computes `a^2` for `a` from `Fq^4 = Fq^2[V](V^2 - ksi)` where `V` is from Fq^2 extended field.
/// For more reference see https://eprint.iacr.org/2010/354.pdf Algorithm 9
template <typename F>
constexpr std::pair<Fq2T<F>, Fq2T<F>> fq4_square(const std::pair<Fq2T<F>, Fq2T<F>>& a) noexcept
{
    const auto& [a0, a1] = a;

    const auto t0 = a0 * a0;
    const auto t1 = a1 * a1;

    const auto c0 = t1 * ksi + t0;
    auto c1 = a0 + a1;
    c1 = c1 * c1 - t0 - t1;

    return {c0, c1};
}

/// Computes `c^2` for `c` from the cyclotomic subgroup of Fq^12, i.e. `c^(p^4 - p^2 + 1) == 1`
/// where `p` is FieldPrime. This holds after the easy part of the final exponentiation.
template <typename F>
constexpr Fq12T<F> cyclotomic_square(const Fq12T<F>& c) noexcept
{
    const auto& [g, h] = c;
    const auto& [g0, g1, g2] = g;
    const auto& [h0, h1, h2] = h;

    const auto [t00, t11] = fq4_square<F>({g0, h1});
    const auto [t01, t12] = fq4_square<F>({h0, g2});  // Typo in paper t01 <-> t12
    const auto [t02, aux] = fq4_square<F>({g1, h2});

    const auto t10 = aux * ksi;

    const auto c00 = (t00 + t00 + t00) - (g0 + g0);
    const auto c01 = (t01 + t01 + t01) - (g1 + g1);
    const auto c02 = (t02 + t02 + t02) - (g2 + g2);

    const auto c10 = h0 + h0 + t10 + t10 + t10;
    const auto c11 = h1 + h1 + t11 + t11 + t11;
    const auto c12 = h2 + h2 + t12 + t12 + t12;

    return {Fq6T<F>{c00, c01, c02}, Fq6T<F>{c10, c11, c12}};
}

/// Computes `a^X` where `X` is the curve seed parameter
/// and `a` is from cyclotomic subgroup of Fq^12.
template <typename F>
constexpr Fq12T<F> cyclotomic_pow_to_X(const Fq12T<F>& a) noexcept
{
    return pow_by_X(
        a, [](const auto& f) { return cyclotomic_square(f); },
        [](const auto& f, const auto& g) { return f * g; },
        [](const auto& f) { return f.conjugate(); });
}

}  // namespace evmone::crypto::bn254
