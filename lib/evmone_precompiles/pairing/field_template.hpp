// evmone: Fast Ethereum Virtual Machine implementation
// Copyright 2024 The evmone Authors.
// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "../ecc.hpp"
#include <array>
#include <concepts>
#include <type_traits>

namespace evmone::crypto::ecc
{
/// Implements extension field over the base field or other extension fields.
/// It is a template struct which can be reused for different pairing implementations.
template <typename ConfigT>
struct ExtFieldElem
{
    using ValueT = ConfigT::ValueT;
    using Base = ConfigT::BaseFieldT;
    static constexpr auto DEGREE = ConfigT::DEGREE;
    using CoeffArrT = std::array<ValueT, DEGREE>;

    CoeffArrT coeffs = {};

    constexpr ExtFieldElem() noexcept = default;

    /// Creates the element with the coefficients op(0), op(1), ..., computed in place.
    template <typename Op>
    [[gnu::always_inline]] constexpr ExtFieldElem(std::in_place_t, Op op) noexcept
      : ExtFieldElem{std::in_place, op, std::make_index_sequence<DEGREE>{}}
    {}

    /// Converts the element e of the same field with another arithmetic of the base field, see
    /// FieldElement.
    template <typename C>
    constexpr explicit ExtFieldElem(const ExtFieldElem<C>& e) noexcept
      : ExtFieldElem{std::in_place, [&](size_t i) { return ValueT{e[i]}; }}
    {}

    /// Create an element from its coefficients, e.g. Fq2{a0, a1}.
    template <typename... Ts>
        requires(sizeof...(Ts) == DEGREE && (std::same_as<Ts, ValueT> && ...))
    constexpr explicit(false) ExtFieldElem(Ts... cs) noexcept : coeffs{cs...}
    {}

    /// Create an element from literal coefficient values, converted to the underlying
    /// representation at compile-time. Allows defining constants as e.g. Fq2{1, 2}.
    template <typename... Ts>
        requires(sizeof...(Ts) == DEGREE && (std::constructible_from<ValueT, Ts> && ...) &&
                 (!std::same_as<std::remove_cvref_t<Ts>, ValueT> && ...))
    consteval explicit(false) ExtFieldElem(const Ts&... cs) noexcept : coeffs{ValueT{cs}...}
    {}

    /// Returns the conjugate of a degree-2 extension field element: (a, b) → (a, -b).
    constexpr ExtFieldElem conjugate() const noexcept
        requires(DEGREE == 2)
    {
        return {coeffs[0], -coeffs[1]};
    }

    constexpr ValueT& operator[](size_t i) noexcept { return coeffs[i]; }
    constexpr const ValueT& operator[](size_t i) const noexcept { return coeffs[i]; }

    /// Returns the I-th coefficient, for the structured bindings, e.g. auto& [a0, a1] = a.
    template <size_t I>
    constexpr ValueT& get() noexcept
    {
        return std::get<I>(coeffs);
    }

    template <size_t I>
    constexpr const ValueT& get() const noexcept
    {
        return std::get<I>(coeffs);
    }

    static constexpr ExtFieldElem one() noexcept
    {
        ExtFieldElem res;
        res[0] = ValueT::one();
        return res;
    }

    constexpr ExtFieldElem inv() const noexcept { return inverse(*this); }

    friend constexpr ExtFieldElem operator+(const ExtFieldElem& e1, const ExtFieldElem& e2) noexcept
    {
        return {std::in_place, [&](size_t i) { return e1[i] + e2[i]; }};
    }

    friend constexpr ExtFieldElem operator-(const ExtFieldElem& e1, const ExtFieldElem& e2) noexcept
    {
        return {std::in_place, [&](size_t i) { return e1[i] - e2[i]; }};
    }

    friend constexpr ExtFieldElem operator-(const ExtFieldElem& e) noexcept
    {
        return {std::in_place, [&](size_t i) { return -e[i]; }};
    }

    [[gnu::always_inline]] friend constexpr ExtFieldElem operator*(
        const ExtFieldElem& e1, const ExtFieldElem& e2) noexcept
    {
        if constexpr (requires { sqr(e1); })  // Use sqr() if available.
        {
            if (&e1 == &e2)
                return sqr(e1);
        }
        return multiply(e1, e2);
    }

    friend constexpr bool operator==(
        const ExtFieldElem& e1, const ExtFieldElem& e2) noexcept = default;

    friend constexpr bool operator==(const ExtFieldElem& e, zero_t) noexcept
    {
        return e == ExtFieldElem{};
    }

    friend constexpr ExtFieldElem operator*(const ExtFieldElem& e, const Base& s) noexcept
    {
        return {std::in_place, [&](size_t i) { return e[i] * s; }};
    }

private:
    template <typename Op, size_t... I>
    [[gnu::always_inline]] constexpr ExtFieldElem(
        std::in_place_t, Op op, std::index_sequence<I...>) noexcept
      : coeffs{op(I)...}
    {
        // Computed in place, the coefficients are not copied: GCC copies them with 16-byte loads,
        // which miss the store forwarding from the 8-byte stores of their words.
    }
};

}  // namespace evmone::crypto::ecc

template <typename ConfigT>
struct std::tuple_size<evmone::crypto::ecc::ExtFieldElem<ConfigT>>
  : std::integral_constant<size_t, ConfigT::DEGREE>
{};

template <size_t I, typename ConfigT>
struct std::tuple_element<I, evmone::crypto::ecc::ExtFieldElem<ConfigT>>
{
    using type = ConfigT::ValueT;
};
