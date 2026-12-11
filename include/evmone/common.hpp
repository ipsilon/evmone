// evmone: Fast Ethereum Virtual Machine implementation
// Copyright 2026 The evmone Authors.
// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <bit>
#include <compare>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <functional>
#include <memory>

/// Exports a function from the evmone shared library.
#if defined(_MSC_VER) || defined(__MINGW32__)
#define EVMONE_EXPORT __declspec(dllexport)
#else
#define EVMONE_EXPORT __attribute__((visibility("default")))
#endif

namespace evmone
{
/// The 20-byte address of an account.
struct alignas(4) Address
{
    /// The bytes, in the order of the encoding.
    uint8_t bytes[20]{};

    friend constexpr bool operator==(const Address& a, const Address& b) noexcept
    {
        for (size_t i = 0; i < NUM_WORDS; ++i)
        {
            if (a.word(i) != b.word(i))
                return false;
        }
        return a.tail() == b.tail();
    }

    /// Orders the addresses by their bytes, in lexicographic order.
    friend constexpr auto operator<=>(const Address&, const Address&) noexcept = default;

private:
    friend std::hash<Address>;

    /// The number of the machine words in the bytes, followed by a 32-bit tail on 64-bit targets.
    static constexpr size_t NUM_WORDS = sizeof(bytes) / sizeof(size_t);

    /// Returns the bytes [offset, offset + sizeof(T)) as a word, in the byte order of the target.
    template <typename T>
    [[nodiscard]] constexpr T load(size_t offset) const noexcept
    {
        if consteval
        {
            T w = 0;
            for (size_t j = 0; j < sizeof(T); ++j)
                w |= T{bytes[offset + j]}
                     << (8 * (std::endian::native == std::endian::little ? j : sizeof(T) - 1 - j));
            return w;
        }
        // With the alignment known these are word loads, also where unaligned loads are slow,
        // as on RISC-V. A cast to a word pointer instead would break the aliasing rules.
        T w;
        std::memcpy(&w, std::assume_aligned<alignof(Address)>(&bytes[offset]), sizeof(w));
        return w;
    }

    /// Returns the machine word at index i, in the byte order of the target.
    [[nodiscard]] constexpr size_t word(size_t i) const noexcept
    {
        return load<size_t>(i * sizeof(size_t));
    }

    /// Returns the bytes past the machine words as a word, in the byte order of the target.
    [[nodiscard]] constexpr uint32_t tail() const noexcept
    {
        if constexpr (NUM_WORDS * sizeof(size_t) == sizeof(bytes))
            return 0;
        else
            return load<uint32_t>(NUM_WORDS * sizeof(size_t));
    }
};
static_assert(sizeof(Address) == 20 && alignof(Address) == 4);
static_assert(sizeof(Address) % sizeof(size_t) == 0 || sizeof(Address) % sizeof(size_t) == 4);
}  // namespace evmone

/// The hash of an Address for unordered containers.
template <>
struct std::hash<evmone::Address>
{
    constexpr size_t operator()(const evmone::Address& a) const noexcept
    {
        // FNV-1a over the words instead of the bytes, with the size_t-wide parameters.
        constexpr auto WIDE = sizeof(size_t) == sizeof(uint64_t);
        constexpr auto PRIME = static_cast<size_t>(WIDE ? 0x100000001b3 : 0x01000193);
        auto h = static_cast<size_t>(WIDE ? 0xcbf29ce484222325 : 0x811c9dc5);
        for (size_t i = 0; i < evmone::Address::NUM_WORDS; ++i)
            h = (h ^ a.word(i)) * PRIME;
        if constexpr (sizeof(a.bytes) % sizeof(size_t) != 0)
            h = (h ^ a.tail()) * PRIME;
        return h;
    }
};
