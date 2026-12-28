// evmone: Fast Ethereum Virtual Machine implementation
// Copyright 2026 The evmone Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <cstddef>
#include <utility>

namespace evmone::crypto
{
/// Calls f(std::integral_constant<size_t, I>{}) for I = 0, 1, ..., N-1, in this order.
template <size_t N, typename F>
[[gnu::always_inline]] constexpr void unroll(F f) noexcept
{
    // TODO(GCC): A fold expression, not a loop: GCC unrolls loops only after inlining, too late
    //   to keep an array of the caller in registers.
    [&]<size_t... I> [[gnu::always_inline]] (std::index_sequence<I...>) {
        (f(std::integral_constant<size_t, I>{}), ...);
    }(std::make_index_sequence<N>{});
}
}  // namespace evmone::crypto
