// evmone: Fast Ethereum Virtual Machine implementation
// Copyright 2024 The evmone Authors.
// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "../../bn254.hpp"
#include "../../ecc.hpp"
#include "../field_template.hpp"

namespace evmone::crypto::bn254
{
using namespace intx;

// Extension fields implemented based on https://hackmd.io/@jpw/bn254#Field-extension-towers
// Fq, Fq2Config, Fq2, and E2 live in bn254.hpp to be reachable from the precompile boundary.

/// Specifies Fq^6 extension field for bn254 curve with the base field F. Fq^2 field extended with
/// irreducible `v^3 - (9 + u)` polynomial over the Fq^2 field. `v` is the Fq^6 field element.
template <typename F>
struct Fq6Config
{
    using BaseFieldT = F;
    using ValueT = Fq2T<F>;
    static constexpr uint8_t DEGREE = 3;
};
template <typename F>
using Fq6T = ecc::ExtFieldElem<Fq6Config<F>>;

struct ksi_t
{};

/// The non-residue ksi = 9 + u defining the Fq^6 extension.
inline constexpr ksi_t ksi;

/// Specifies Fq^12 extension field for bn254 curve with the base field F. Fq^6 field extended with
/// irreducible `w^2 - v` polynomial over the Fq^6 field. `v` is the Fq^6 field element.
/// `w` is Fq^12 field element.
template <typename F>
struct Fq12Config
{
    using BaseFieldT = F;
    using ValueT = Fq6T<F>;

    static constexpr uint8_t DEGREE = 2;
};
template <typename F>
using Fq12T = ecc::ExtFieldElem<Fq12Config<F>>;

/// Multiplies two Fq^2 field elements
template <typename F>
constexpr Fq2T<F> multiply(const Fq2T<F>& a, const Fq2T<F>& b) noexcept
{
    const auto& [a0, a1] = a;
    const auto& [b0, b1] = b;

    if constexpr (requires(F& c) { mul_complex(c, c, a0, a1, b0, b1); })
    {
        // Karatsuba with one reduction per coefficient.
        F c0;
        F c1;
        mul_complex(c0, c1, a0, a1, b0, b1);
        return {c0, c1};
    }
    else
    {
        // Karatsuba: for u^2 == -1 the product is (t0 - t1) + ((a0+a1)(b0+b1) - t0 - t1)*u,
        // trading one of the schoolbook's 4 base field multiplications for 3 additions.
        // TODO: Lazy reduction as in ModArithAdx needs wide mul and redc in ModArith.
        const auto t0 = a0 * b0;
        const auto t1 = a1 * b1;
        return {t0 - t1, (a0 + a1) * (b0 + b1) - t0 - t1};
    }
}

/// Multiplies an Fq^2 field element by ksi.
template <typename F>
constexpr Fq2T<F> operator*(const Fq2T<F>& a, ksi_t) noexcept
{
    // (a0 + a1·u)·(9 + u) = (9a0 − a1) + (a0 + 9a1)·u
    const auto& [a0, a1] = a;
    return {mul9_sub(a0, a1), mul9_add(a1, a0)};
}

struct GammaTag
{};

/// The constant gamma = w² = v defining the Fq^12 extension.
inline constexpr GammaTag GAMMA;

/// Multiplies an Fq^6 field element by gamma.
template <typename F>
constexpr Fq6T<F> operator*(GammaTag, const Fq6T<F>& a) noexcept
{
    // (a0 + a1·v + a2·v²)·v = a2·ksi + a0·v + a1·v², because v³ = ksi.
    const auto& [a0, a1, a2] = a;
    return {a2 * ksi, a0, a1};
}

/// Squares an Fq^2 field element.
template <typename F>
constexpr Fq2T<F> sqr(const Fq2T<F>& a) noexcept
{
    const auto& [a0, a1] = a;

    // (a0 + a1*u)^2 = (a0+a1)*(a0-a1) + 2a0a1*u.
    const auto a0a1 = a0 * a1;
    return {(a0 + a1) * (a0 - a1), a0a1 + a0a1};
}

/// Multiplies two Fq^6 field elements
template <typename F>
constexpr Fq6T<F> multiply(const Fq6T<F>& a, const Fq6T<F>& b) noexcept
{
    const auto& [a0, a1, a2] = a;
    const auto& [b0, b1, b2] = b;

    const auto t0 = a0 * b0;
    const auto t1 = a1 * b1;
    const auto t2 = a2 * b2;

    const auto c0 = ((a1 + a2) * (b1 + b2) - t1 - t2) * ksi + t0;
    const auto c1 = (a0 + a1) * (b0 + b1) - t0 - t1 + t2 * ksi;
    const auto c2 = (a0 + a2) * (b0 + b2) - t0 - t2 + t1;

    return {c0, c1, c2};
}

/// Multiplies two Fq^12 field elements
template <typename F>
constexpr Fq12T<F> multiply(const Fq12T<F>& a, const Fq12T<F>& b) noexcept
{
    const auto& [a0, a1] = a;
    const auto& [b0, b1] = b;

    const auto t0 = a0 * b0;
    const auto t1 = a1 * b1;

    const auto c0 = t0 + GAMMA * t1;
    const auto c1 = (a0 + a1) * (b0 + b1) - t0 - t1;

    return {c0, c1};
}

/// Inverses the Fq^2 field element
template <typename F>
Fq2T<F> inverse(const Fq2T<F>& f) noexcept
{
    const auto& [a0, a1] = f;

    auto t0 = a0 * a0;
    auto t1 = a1 * a1;

    t0 = t0 + t1;
    t1 = t0.inv();

    const auto c0 = a0 * t1;
    const auto c1 = -(a1 * t1);

    return {c0, c1};
}

/// Inverses the Fq^6 field element
template <typename F>
Fq6T<F> inverse(const Fq6T<F>& f) noexcept
{
    const auto& [a0, a1, a2] = f;

    const auto t0 = a0 * a0;
    const auto t1 = a1 * a1;
    const auto t2 = a2 * a2;

    const auto t3 = a0 * a1;
    const auto t4 = a0 * a2;
    const auto t5 = a2 * a1;

    const auto c0 = t0 - t5 * ksi;
    const auto c1 = t2 * ksi - t3;
    const auto c2 = t1 - t4;

    const auto t = a0 * c0 + (a2 * c1 + a1 * c2) * ksi;
    const auto t6 = t.inv();

    return {c0 * t6, c1 * t6, c2 * t6};
}

/// Inverses the Fq^12 field element
template <typename F>
Fq12T<F> inverse(const Fq12T<F>& f) noexcept
{
    const auto& [a0, a1] = f;

    auto t0 = a0 * a0;
    auto t1 = a1 * a1;

    t0 = t0 - GAMMA * t1;
    t1 = t0.inv();

    const auto c0 = a0 * t1;
    const auto c1 = -(a1 * t1);

    return {c0, c1};
}
}  // namespace evmone::crypto::bn254
