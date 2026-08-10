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

/// Specifies Fq^6 extension field for bn254 curve. Fq^2 field extended with irreducible
/// `v^3 - (9 + u)` polynomial over the Fq^2 field. `v` is the Fq^6 field element.
struct Fq6Config
{
    using BaseFieldT = Fq;
    using ValueT = Fq2;
    static constexpr uint8_t DEGREE = 3;
};
using Fq6 = ecc::ExtFieldElem<Fq6Config>;

struct ksi_t
{};

/// The non-residue ksi = 9 + u defining the Fq^6 extension.
inline constexpr ksi_t ksi;

/// Specifies Fq^12 extension field for bn254 curve. Fq^6 field extended with irreducible
/// `w^2 - v` polynomial over the Fq^6 field. `v` is the Fq^6 field element.
/// `w` is Fq^12 field element.
struct Fq12Config
{
    using BaseFieldT = Fq;
    using ValueT = Fq6;

    static constexpr uint8_t DEGREE = 2;
};
using Fq12 = ecc::ExtFieldElem<Fq12Config>;

/// Multiplies two Fq^2 field elements
constexpr Fq2 multiply(const Fq2& a, const Fq2& b) noexcept
{
    const auto& [a0, a1] = a;
    const auto& [b0, b1] = b;

    // Karatsuba: for u^2 == -1 the product is (t0 - t1) + ((a0+a1)(b0+b1) - t0 - t1)*u,
    // trading one of the schoolbook's 4 base field multiplications for 3 additions.
    // TODO: Lazy reduction (https://eprint.iacr.org/2010/526) needs wide mul and redc in ModArith.
    const auto t0 = a0 * b0;
    const auto t1 = a1 * b1;
    return {t0 - t1, (a0 + a1) * (b0 + b1) - t0 - t1};
}

/// Multiplies an Fq^2 field element by ksi.
constexpr Fq2 operator*(const Fq2& a, ksi_t) noexcept
{
    // (a0 + a1·u)·(9 + u) = (9a0 − a1) + (a0 + 9a1)·u needs 2 multiplications instead of 4.
    // TODO: The multiplications by 9 can be done with additions only. This is now faster
    //   with Clang but much slower with GCC: revisit once Fq addition and multiplication
    //   are optimized.
    constexpr Fq NINE{9_u256};
    const auto& [a0, a1] = a;
    return {a0 * NINE - a1, a1 * NINE + a0};
}

struct GammaTag
{};

/// The constant gamma = w² = v defining the Fq^12 extension.
inline constexpr GammaTag GAMMA;

/// Multiplies an Fq^6 field element by gamma.
constexpr Fq6 operator*(GammaTag, const Fq6& a) noexcept
{
    // (a0 + a1·v + a2·v²)·v = a2·ksi + a0·v + a1·v², because v³ = ksi.
    const auto& [a0, a1, a2] = a;
    return {a2 * ksi, a0, a1};
}

/// Squares an Fq^2 field element.
constexpr Fq2 sqr(const Fq2& a) noexcept
{
    const auto& [a0, a1] = a;

    // (a0 + a1*u)^2 = (a0+a1)*(a0-a1) + 2a0a1*u.
    const auto a0a1 = a0 * a1;
    return {(a0 + a1) * (a0 - a1), a0a1 + a0a1};
}

/// Multiplies two Fq^6 field elements
constexpr Fq6 multiply(const Fq6& a, const Fq6& b) noexcept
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
constexpr Fq12 multiply(const Fq12& a, const Fq12& b) noexcept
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
inline Fq2 inverse(const Fq2& f) noexcept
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
inline Fq6 inverse(const Fq6& f) noexcept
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
inline Fq12 inverse(const Fq12& f) noexcept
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
