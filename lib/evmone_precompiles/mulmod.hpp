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

/// Multiplies each word of x by y and adds the matching word of p, propagating a carry to the next
/// word. Starts with the initial carry c. Stores the result in r. Returns the final carry.
/// r[] = p[] + x[] * y (+ c). r may alias p at the same or a lower word: the words go in
/// increasing order.
template <size_t N>
[[gnu::always_inline]] constexpr uint64_t addmul(std::span<uint64_t, N> r,
    std::type_identity_t<std::span<const uint64_t, N>> p,
    std::type_identity_t<std::span<const uint64_t, N>> x, uint64_t y, uint64_t c = 0) noexcept
{
    // TODO(clang-22): Clang 22 inlines it without always_inline.
    assert(r.size() == p.size());
    assert(r.size() == x.size());

    if constexpr (N != std::dynamic_extent)
    {
        unroll<N>([&] [[gnu::always_inline]] (
                      size_t i) { std::tie(c, r[i]) = addmul(p[i], x[i], y, c); });
    }
    else
    {
        // TODO(GCC-15): GCC 14 and older ignore the pragma on a loop to x.size() in a template.
        const auto n = x.size();
#pragma GCC unroll 4
        for (size_t i = 0; i != n; ++i)
            std::tie(c, r[i]) = addmul(p[i], x[i], y, c);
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
