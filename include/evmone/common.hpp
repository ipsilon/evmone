// evmone: Fast Ethereum Virtual Machine implementation
// Copyright 2026 The evmone Authors.
// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <algorithm>
#include <bit>
#include <cassert>
#include <cstdint>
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
struct Address
{
    /// The bytes, in the order of the encoding.
    alignas(4) uint8_t bytes[20]{};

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
    friend constexpr std::strong_ordering operator<=>(const Address& a, const Address& b) noexcept
    {
        // The words in the big-endian byte order compare as their bytes do.
        const auto be = [](auto word) noexcept {
            if constexpr (std::endian::native == std::endian::little)
                return std::byteswap(word);
            else
                return word;
        };
        for (size_t i = 0; i < NUM_WORDS; ++i)
        {
            if (a.word(i) != b.word(i))
                return be(a.word(i)) <=> be(b.word(i));
        }
        return be(a.tail()) <=> be(b.tail());
    }

private:
    friend std::hash<Address>;

    /// The number of the machine words before the last 4 bytes.
    static constexpr size_t NUM_WORDS = (sizeof(bytes) - sizeof(uint32_t)) / sizeof(size_t);

    /// Returns the bytes [offset, offset + sizeof(T)) as a word, in the byte order of the target.
    /// The offset must be a multiple of the alignment of Address.
    template <typename T>
    [[nodiscard]] constexpr T load(size_t offset) const noexcept
    {
        assert(offset % alignof(Address) == 0);
        // The known alignment gives aligned loads instead of byte loads, e.g. on RISC-V.
        uint8_t b[sizeof(T)];
        std::copy_n(std::assume_aligned<alignof(Address)>(&bytes[offset]), sizeof(T), b);
        return std::bit_cast<T>(b);
    }

    /// Returns the machine word at index i, in the byte order of the target.
    [[nodiscard]] constexpr size_t word(size_t i) const noexcept
    {
        return load<size_t>(i * sizeof(size_t));
    }

    /// Returns the last 4 bytes as a word, in the byte order of the target.
    [[nodiscard]] constexpr uint32_t tail() const noexcept
    {
        return load<uint32_t>(NUM_WORDS * sizeof(size_t));
    }
};

/// A 32-byte value without arithmetic, such as a storage key or value or a log topic.
struct Bytes32
{
    /// The bytes, in the order of the encoding.
    alignas(size_t) uint8_t bytes[32]{};

    friend constexpr bool operator==(const Bytes32& a, const Bytes32& b) noexcept
    {
        // TODO: Measure the comparison without branches, the OR of the XORs of the words, here
        //   and in Address. GCC and Clang compile it to fewer instructions than this loop.
        for (size_t i = 0; i < NUM_WORDS; ++i)
        {
            if (a.word(i) != b.word(i))
                return false;
        }
        return true;
    }

    /// Orders the values by their bytes, in lexicographic order.
    friend constexpr std::strong_ordering operator<=>(const Bytes32& a, const Bytes32& b) noexcept
    {
        // The words in the big-endian byte order compare as their bytes do.
        const auto be = [](size_t word) noexcept {
            if constexpr (std::endian::native == std::endian::little)
                return std::byteswap(word);
            else
                return word;
        };
        for (size_t i = 0; i < NUM_WORDS; ++i)
        {
            if (a.word(i) != b.word(i))
                return be(a.word(i)) <=> be(b.word(i));
        }
        return std::strong_ordering::equal;
    }

private:
    friend std::hash<Bytes32>;

    /// The number of the machine words.
    static constexpr size_t NUM_WORDS = sizeof(bytes) / sizeof(size_t);

    /// Returns the machine word at index i, in the byte order of the target.
    [[nodiscard]] constexpr size_t word(size_t i) const noexcept
    {
        // The known alignment gives aligned loads instead of byte loads, e.g. on RISC-V.
        uint8_t b[sizeof(size_t)];
        std::copy_n(
            std::assume_aligned<alignof(Bytes32)>(&bytes[i * sizeof(size_t)]), sizeof(size_t), b);
        return std::bit_cast<size_t>(b);
    }
};

/// A hash, such as a Keccak-256 hash, a trie root or a blob versioned hash.
///
/// A Hash binds to a const Bytes32&. A Bytes32 converts to a Hash only explicitly, as Hash{b}.
struct Hash : Bytes32
{};
}  // namespace evmone

/// The hash of an Address for unordered containers: FNV-1a of the size_t width, over the words
/// instead of the bytes.
template <>
struct std::hash<evmone::Address>
{
    constexpr size_t operator()(const evmone::Address& a) const noexcept
    {
        constexpr auto WIDE = sizeof(size_t) == sizeof(uint64_t);
        constexpr size_t PRIME = WIDE ? 0x100000001b3 : 0x01000193;
        size_t h = WIDE ? 0xcbf29ce484222325 : 0x811c9dc5;
        for (size_t i = 0; i < evmone::Address::NUM_WORDS; ++i)
            h = (h ^ a.word(i)) * PRIME;
        return (h ^ a.tail()) * PRIME;
    }
};

/// The hash of a Bytes32 for unordered containers: FNV-1a of the size_t width, over the words
/// instead of the bytes.
template <>
struct std::hash<evmone::Bytes32>
{
    constexpr size_t operator()(const evmone::Bytes32& a) const noexcept
    {
        constexpr auto WIDE = sizeof(size_t) == sizeof(uint64_t);
        constexpr size_t PRIME = WIDE ? 0x100000001b3 : 0x01000193;
        size_t h = WIDE ? 0xcbf29ce484222325 : 0x811c9dc5;
        for (size_t i = 0; i < evmone::Bytes32::NUM_WORDS; ++i)
            h = (h ^ a.word(i)) * PRIME;
        return h;
    }
};

/// The hash of a Hash is the hash of its Bytes32.
template <>
struct std::hash<evmone::Hash> : std::hash<evmone::Bytes32>
{};
