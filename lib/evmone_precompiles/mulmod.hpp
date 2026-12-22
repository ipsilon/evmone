// evmone: Fast Ethereum Virtual Machine implementation
// Copyright 2025 The evmone Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include "modarith.hpp"
#include "unroll.hpp"
#include <intx/intx.hpp>
#include <ranges>
#include <span>

namespace evmone::crypto
{
using namespace intx;

/// Compares two same-size little-endian word arrays as unsigned integers: returns true if x < y.
constexpr bool less(std::span<const uint64_t> x, std::span<const uint64_t> y) noexcept
{
    assert(x.size() == y.size());
    return std::ranges::lexicographical_compare(std::views::reverse(x), std::views::reverse(y));
}

/// Subtracts y from x: x[] -= y[]. The result is truncated to the size of x.
template <size_t N>
constexpr void sub(
    std::span<uint64_t, N> x, std::type_identity_t<std::span<const uint64_t, N>> y) noexcept
{
    assert(x.size() >= y.size());

    bool borrow = false;
    if constexpr (N != std::dynamic_extent)
    {
        unroll<N>([&] [[gnu::always_inline]] (
                      size_t i) { std::tie(x[i], borrow) = subc(x[i], y[i], borrow); });
    }
    else
    {
        for (size_t i = 0; i < y.size(); ++i)
            std::tie(x[i], borrow) = subc(x[i], y[i], borrow);
        for (size_t i = y.size(); borrow && i < x.size(); ++i)
            std::tie(x[i], borrow) = subc(x[i], uint64_t{0}, borrow);
    }
}

/// Multiplies multi-word x by single word y: r[] = x[] * y. Returns the carry word.
[[gnu::always_inline]] constexpr uint64_t mul(
    std::span<uint64_t> r, std::span<const uint64_t> x, uint64_t y) noexcept
{
    // TODO(clang-22): Clang 22 inlines it without always_inline.
    assert(r.size() == x.size());

    uint64_t c = 0;
#pragma GCC unroll 4
    for (size_t i = 0; i != x.size(); ++i)
        std::tie(c, r[i]) = addmul(0, x[i], y, c);
    return c;
}

/// Adds x[] * y and the carry word c to r: r[] += x[] * y + c. Returns the carry word.
template <size_t N>
[[gnu::always_inline]] constexpr uint64_t addmul(std::span<uint64_t, N> r,
    std::type_identity_t<std::span<const uint64_t, N>> x, uint64_t y, uint64_t c = 0) noexcept
{
    // TODO(clang-22): Clang 22 inlines it without always_inline.
    assert(r.size() == x.size());

    if constexpr (N != std::dynamic_extent)
    {
        unroll<N>([&] [[gnu::always_inline]] (
                      size_t i) { std::tie(c, r[i]) = addmul(r[i], x[i], y, c); });
    }
    else
    {
        // Advance the spans instead of an index: a multiplication by a memory operand with an index
        // register is slower on some CPUs, e.g. AMD Zen 3.
        for (; x.size() >= 4; r = r.subspan(4), x = x.subspan(4))
            c = addmul(r.template first<4>(), x.template first<4>(), y, c);
        for (size_t i = 0; i != x.size(); ++i)
            std::tie(c, r[i]) = addmul(r[i], x[i], y, c);
    }
    return c;
}

/// Copies s to d: d[] = s[].
template <size_t N>
    requires(N != std::dynamic_extent)
[[gnu::always_inline]] constexpr void copy(
    std::span<uint64_t, N> d, std::type_identity_t<std::span<const uint64_t, N>> s) noexcept
{
    // TODO(GCC): The copy is unrolled because GCC vectorizes a loop or std::copy_n, and its
    //   16-byte loads then wait for the 8-byte stores to s[], which cannot be forwarded.
    unroll<N>([&] [[gnu::always_inline]] (size_t i) { d[i] = s[i]; });
}

}  // namespace evmone::crypto
