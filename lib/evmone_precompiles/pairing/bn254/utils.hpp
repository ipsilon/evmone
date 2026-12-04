// evmone: Fast Ethereum Virtual Machine implementation
// Copyright 2024 The evmone Authors.
// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "fields.hpp"

namespace evmone::crypto::bn254
{
/// Defines coefficients needed for fast Frobenius endomorphism computation.
/// For more ref see https://eprint.iacr.org/2010/354.pdf 3.2 Frobenius Operator.
inline constexpr std::array<std::array<Fq2, 5>, 3> FROBENIUS_COEFFS = {{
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
constexpr bool is_on_twisted_curve(const ecc::AffinePoint<E2>& p) noexcept
{
    const auto x3 = p.x * p.x * p.x;
    const auto y2 = p.y * p.y;

    return y2 == x3 + E2::B;
}

// Frobenius endomorphism related functions are implemented based on
// https://hackmd.io/@jpw/bn254#mathbb-G_2-membership-check-using-efficient-endomorphism
// and
// https://eprint.iacr.org/2010/354.pdf 3.2 Frobenius Operator

/// Computes Frobenius endomorphism of point `p` in Jacobian coordinates from twisted curve
/// over Fq2 extended field.
/// This specialisation computes Frobenius and Frobenius^3
/// TODO: add reference that it's exactly the same as untwist->frobenius->twist
template <int P>
constexpr ecc::JacobianPoint<E2> endomorphism(const ecc::JacobianPoint<E2>& p) noexcept
    requires(P == 1 || P == 3)
{
    return {
        p.x.conjugate() * FROBENIUS_COEFFS[P - 1][1],
        p.y.conjugate() * FROBENIUS_COEFFS[P - 1][2],
        p.z.conjugate(),
    };
}

/// Computes Frobenius endomorphism of point `p` in Jacobian coordinates from twisted curve
/// over Fq^2 extended field.
/// This specialisation computes Frobenius^2
template <int P>
constexpr ecc::JacobianPoint<E2> endomorphism(const ecc::JacobianPoint<E2>& p) noexcept
    requires(P == 2)
{
    return {
        p.x * FROBENIUS_COEFFS[1][1],
        p.y * FROBENIUS_COEFFS[1][2],
        p.z,
    };
}

/// Computes Frobenius endomorphism of point `p` in affine coordinates from twisted curve
/// over Fq^2 extended field.
/// This specialisation computes Frobenius and Frobenius^3
template <int P>
constexpr ecc::AffinePoint<E2> endomorphism(const ecc::AffinePoint<E2>& p) noexcept
    requires(P == 1 || P == 3)
{
    return {
        p.x.conjugate() * FROBENIUS_COEFFS[P - 1][1],
        p.y.conjugate() * FROBENIUS_COEFFS[P - 1][2],
    };
}

/// Computes Frobenius endomorphism of point `p` in affine coordinates from twisted curve
/// over Fq^2 extended field.
/// This specialisation computes Frobenius^2
template <int P>
constexpr ecc::AffinePoint<E2> endomorphism(const ecc::AffinePoint<E2>& p) noexcept
    requires(P == 2)
{
    return {
        p.x * FROBENIUS_COEFFS[1][1],
        p.y * FROBENIUS_COEFFS[1][2],
    };
}

/// Computes Frobenius endomorphism for Fq12 field member values
/// This specialisation computes Frobenius and Frobenius^3
template <int P>
constexpr Fq12 endomorphism(const Fq12& f) noexcept
    requires(P == 1 || P == 3)
{
    return {
        Fq6{
            f[0][0].conjugate(),
            f[0][1].conjugate() * FROBENIUS_COEFFS[P - 1][1],
            f[0][2].conjugate() * FROBENIUS_COEFFS[P - 1][3],
        },
        Fq6{
            f[1][0].conjugate() * FROBENIUS_COEFFS[P - 1][0],
            f[1][1].conjugate() * FROBENIUS_COEFFS[P - 1][2],
            f[1][2].conjugate() * FROBENIUS_COEFFS[P - 1][4],
        },
    };
}

/// Computes Frobenius operator for Fq12 field member values
/// This specialization computes Frobenius^2
template <int P>
constexpr Fq12 endomorphism(const Fq12& f) noexcept
    requires(P == 2)
{
    return {
        Fq6{
            f[0][0],
            f[0][1] * FROBENIUS_COEFFS[1][1],
            f[0][2] * FROBENIUS_COEFFS[1][3],
        },
        Fq6{
            f[1][0] * FROBENIUS_COEFFS[1][0],
            f[1][1] * FROBENIUS_COEFFS[1][2],
            f[1][2] * FROBENIUS_COEFFS[1][4],
        },
    };
}

/// Computes `P0 + P1` in Jacobian coordinates.
/// P0 and P1 must not be the point at infinity, and must not be equal or negations of each other.
constexpr ecc::JacobianPoint<E2> add(
    const ecc::JacobianPoint<E2>& P0, const ecc::JacobianPoint<E2>& P1) noexcept
{
    const auto& x0 = P0.x;
    const auto& y0 = P0.y;
    const auto& z0 = P0.z;

    const auto& x1 = P1.x;
    const auto& y1 = P1.y;
    const auto& z1 = P1.z;

    const auto z0_squared = z0 * z0;
    const auto z0_cubed = z0 * z0_squared;

    const auto z1_squared = z1 * z1;
    const auto z1_cubed = z1 * z1_squared;

    const auto U1 = x0 * z1_squared;
    const auto U2 = x1 * z0_squared;
    const auto S1 = y0 * z1_cubed;
    const auto S2 = y1 * z0_cubed;
    const auto H = U2 - U1;  // x1 * z0^2 - x0 * z1^2
    const auto R = S2 - S1;  // y1 * z0^3 - y0 * z1 ^3

    const auto H_squared = H * H;
    const auto H_cubed = H * H_squared;
    const auto R_squared = R * R;

    const auto V = U1 * H_squared;

    const auto X3 = R_squared - H_cubed - (V + V);
    const auto Y3 = R * (V - X3) - S1 * H_cubed;
    const auto Z3 = H * z0 * z1;

    return {X3, Y3, Z3};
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

/// Addchain generated algorithm raising `a` to the power of X (curve seed),
/// with `sqr` squaring a value and `mul` combining two of them.
template <typename T, typename SqrFn, typename MulFn>
constexpr T pow_by_X(const T& a, SqrFn sqr, MulFn mul) noexcept
{
    auto t0 = sqr(a);
    auto t2 = sqr(t0);
    auto c = sqr(t2);
    auto t4 = sqr(c);
    auto t6 = mul(a, t4);
    t4 = mul(t6, t0);
    auto t8 = mul(a, t4);
    auto t10 = mul(c, t6);
    auto t12 = sqr(t6);
    t8 = mul(t8, t4);
    t4 = mul(t8, t0);
    t12 = n_sqr<6>(t12, sqr);
    t2 = mul(t12, t2);
    t2 = mul(t2, t10);
    t2 = n_sqr<7>(t2, sqr);
    t10 = mul(t2, t10);
    t10 = n_sqr<8>(t10, sqr);
    t10 = mul(t10, t4);
    t0 = mul(t10, t0);
    t0 = n_sqr<6>(t0, sqr);
    t6 = mul(t0, t6);
    t6 = n_sqr<8>(t6, sqr);
    t6 = mul(t6, t4);
    t6 = n_sqr<6>(t6, sqr);
    t6 = mul(t6, t4);
    t6 = n_sqr<10>(t6, sqr);
    t8 = mul(t6, t8);
    t8 = n_sqr<6>(t8, sqr);
    t4 = mul(t4, t8);
    c = mul(t4, c);

    return c;
}

/// Multiplies the point `a` by X.
constexpr ecc::JacobianPoint<E2> operator*(const ecc::JacobianPoint<E2>& a, X_t) noexcept
{
    return pow_by_X(
        a, [](const auto& p) { return dbl(p); },
        [](const auto& p, const auto& q) { return add(p, q); });
}

/// Checks that point `p_aff` is in proper subgroup of points from twisted curve over Fq2 field.
/// For more details see https://eprint.iacr.org/2022/348.pdf Example 1 from 3.1.2 Examples
constexpr bool g2_subgroup_check(const ecc::AffinePoint<E2>& p_aff) noexcept
{
    const auto p = ecc::JacobianPoint<E2>{p_aff};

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
struct Line
{
    Fq2 t0;
    Fq2 t1;
    Fq2 t2;
};

/// Doubles the point T on the twisted curve and returns the line tangent to the untwisted T.
constexpr Line dbl_with_line(ecc::JacobianPoint<E2>& T) noexcept
{
    const auto& [x, y, z] = T;

    const auto y_squared = y * y;
    const auto x_squared = x * x;
    const auto z_squared = z * z;
    const auto y_4 = y_squared * y_squared;
    const auto _4y_4 = y_4 + y_4 + y_4 + y_4;

    const auto R = y_squared + y_squared;
    const auto A = (x + R);
    const auto S = A * A - x_squared - _4y_4;  // 2xR = (x+R)^2 - x^2 - R^2
    const auto M = x_squared + x_squared + x_squared;

    const auto N = y + z;

    const auto Xp = M * M - (S + S);
    // Yp and Zp are the negated coordinates of the doubled point, which is the same point in
    // Jacobian coordinates. This negates t0, so that the Line value at P is the tangent's value.
    const auto Yp = (_4y_4 + _4y_4) - M * (S - Xp);
    const auto Zp = y_squared + z_squared - N * N;  // −2yz = y² + z² − (y+z)²

    const Line line{Zp * z_squared, M * z_squared, R - M * x};
    T = {Xp, Yp, Zp};
    return line;
}

/// The line through the untwisted points T and Q, with the terms H and R that the addition
/// T + Q needs as well.
struct AdditionLine
{
    Line line;
    Fq2 H;  ///< Q.x·T.z² − T.x
    Fq2 R;  ///< Q.y·T.z³ − T.y
};

/// Computes the AdditionLine of the points T and Q. Requires T ≠ ±Q.
[[gnu::always_inline]] constexpr AdditionLine addition_line(
    const ecc::JacobianPoint<E2>& T, const ecc::AffinePoint<E2>& Q) noexcept
{
    const auto& [x0, y0, z0] = T;
    const auto& [x1, y1] = Q;

    const auto z0_squared = z0 * z0;
    const auto z0_cubed = z0 * z0_squared;

    const auto U2 = x1 * z0_squared;
    const auto S2 = y1 * z0_cubed;
    const auto H = U2 - x0;
    const auto R = S2 - y0;

    // T ≠ ±Q is an invariant of the Miller loop: T = [m]Q with 1 < m < r for Q of the prime
    // order r. Otherwise H = 0 gives the zero line and the pairing check silently fails.
    assert(H != Fq2{});

    return {
        {
            -H * z0_cubed,   // = x0·z0³ − U2·z0³
            R * z0_squared,  // = S2·z0² − y0·z0²
            y0 * U2 - x0 * S2,
        },
        H,
        R,
    };
}

/// Returns the line through the untwisted points T and Q.
constexpr Line line_through(const ecc::JacobianPoint<E2>& T, const ecc::AffinePoint<E2>& Q) noexcept
{
    return addition_line(T, Q).line;
}

/// Adds the affine point Q to the point T on the twisted curve and returns the line through
/// the untwisted T and Q.
constexpr Line add_with_line(ecc::JacobianPoint<E2>& T, const ecc::AffinePoint<E2>& Q) noexcept
{
    const auto& [x0, y0, z0] = T;
    const auto [line, H, R] = addition_line(T, Q);

    const auto H_squared = H * H;
    const auto H_cubed = H * H_squared;
    const auto R_squared = R * R;

    const auto V = x0 * H_squared;

    const auto X3 = R_squared - H_cubed - (V + V);
    const auto Y3 = R * (V - X3) - y0 * H_cubed;
    const auto Z3 = H * z0;

    T = {X3, Y3, Z3};
    return line;
}

/// Computes f^2 for f in Fq12. For more ref https://eprint.iacr.org/2010/354.pdf Algorithm 22
[[nodiscard]] constexpr Fq12 square(const Fq12& f) noexcept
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
constexpr std::pair<Fq2, Fq2> fq4_square(const std::pair<Fq2, Fq2>& a) noexcept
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
constexpr Fq12 cyclotomic_square(const Fq12& c) noexcept
{
    const auto& [g, h] = c;
    const auto& [g0, g1, g2] = g;
    const auto& [h0, h1, h2] = h;

    const auto [t00, t11] = fq4_square({g0, h1});
    const auto [t01, t12] = fq4_square({h0, g2});  // Typo in paper t01 <-> t12
    const auto [t02, aux] = fq4_square({g1, h2});

    const auto t10 = aux * ksi;

    const auto c00 = (t00 + t00 + t00) - (g0 + g0);
    const auto c01 = (t01 + t01 + t01) - (g1 + g1);
    const auto c02 = (t02 + t02 + t02) - (g2 + g2);

    const auto c10 = h0 + h0 + t10 + t10 + t10;
    const auto c11 = h1 + h1 + t11 + t11 + t11;
    const auto c12 = h2 + h2 + t12 + t12 + t12;

    return {Fq6{c00, c01, c02}, Fq6{c10, c11, c12}};
}

/// Computes `a^X` where `X` is the curve seed parameter
/// and `a` is from cyclotomic subgroup of Fq^12.
constexpr Fq12 cyclotomic_pow_to_X(const Fq12& a) noexcept
{
    return pow_by_X(
        a, [](const auto& f) { return cyclotomic_square(f); },
        [](const auto& f, const auto& g) { return f * g; });
}

}  // namespace evmone::crypto::bn254
