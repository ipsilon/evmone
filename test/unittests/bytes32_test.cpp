// evmone: Fast Ethereum Virtual Machine implementation
// Copyright 2026 The evmone Authors.
// SPDX-License-Identifier: Apache-2.0

#include <evmc/evmc.hpp>
#include <evmone/common.hpp>
#include <gtest/gtest.h>
#include <random>

using evmone::Bytes32;
using evmone::Hash;

static_assert(sizeof(Bytes32) == 32);
static_assert(alignof(Bytes32) == alignof(size_t));
static_assert(sizeof(Hash) == 32);
static_assert(alignof(Hash) == alignof(size_t));
static_assert(std::is_convertible_v<const Hash&, const Bytes32&>);
static_assert(!std::is_convertible_v<Bytes32, Hash>);

namespace
{
constexpr Bytes32 A{{0x01, 0x02}};
constexpr Bytes32 B{{0x02, 0x01}};
static_assert(A == Bytes32{{0x01, 0x02}} && A != B && A < B && B > A);
static_assert(Hash{A} == A && Hash{A} < Hash{B});

/// Returns pairs of values: random ones, ones that differ in a single byte, and an equal pair.
std::vector<std::pair<Bytes32, Bytes32>> pairs()
{
    std::mt19937 gen{1};  // NOLINT(bugprone-random-generator-seed)
    std::uniform_int_distribution<int> byte{0, 255};
    const auto random_bytes32 = [&] {
        Bytes32 a;
        for (auto& b : a.bytes)
            b = static_cast<uint8_t>(byte(gen));
        return a;
    };

    std::vector<std::pair<Bytes32, Bytes32>> v;
    v.reserve(100 + sizeof(Bytes32) + 1);
    for (int i = 0; i < 100; ++i)
        v.emplace_back(random_bytes32(), random_bytes32());
    for (size_t i = 0; i < sizeof(Bytes32); ++i)
    {
        const auto a = random_bytes32();
        auto b = a;
        b.bytes[i] = static_cast<uint8_t>(b.bytes[i] + 1);
        v.emplace_back(a, b);
    }
    const auto a = random_bytes32();
    v.emplace_back(a, a);
    return v;
}
}  // namespace

TEST(bytes32, equality_and_hash)
{
    for (const auto& [a, b] : pairs())
    {
        const auto equal_bytes = std::ranges::equal(a.bytes, b.bytes);
        EXPECT_EQ(a == b, equal_bytes);
        EXPECT_EQ(std::hash<Bytes32>{}(a) == std::hash<Bytes32>{}(b), equal_bytes);
    }
}

TEST(bytes32, ordering)
{
    for (const auto& [a, b] : pairs())
    {
        EXPECT_EQ(a <=> b, std::lexicographical_compare_three_way(std::begin(a.bytes),
                               std::end(a.bytes), std::begin(b.bytes), std::end(b.bytes)));
    }
}

TEST(bytes32, hash_of_evmc_bytes32)
{
    if constexpr (sizeof(size_t) != sizeof(uint64_t) || std::endian::native != std::endian::little)
        GTEST_SKIP() << "the hashes are the same only on 64-bit little-endian targets";

    const auto evmc_hash = [](const Bytes32& x) {
        return std::hash<evmc::bytes32>{}(std::bit_cast<evmc::bytes32>(x));
    };
    for (const auto& [a, b] : pairs())
    {
        EXPECT_EQ(std::hash<Bytes32>{}(a), evmc_hash(a));
        EXPECT_EQ(std::hash<Bytes32>{}(b), evmc_hash(b));
    }
}

TEST(bytes32, hash_in_constant_evaluation)
{
    static constexpr Bytes32 C{{1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17, 18, 19,
        20, 21, 22, 23, 24, 25, 26, 27, 28, 29, 30, 31, 32}};
    static constexpr auto HASH = std::hash<Bytes32>{}(C);
    // The volatile pointer keeps the optimizer from computing the hash at compile time.
    const Bytes32* const volatile c = &C;
    EXPECT_EQ(std::hash<Bytes32>{}(*c), HASH);
}

TEST(bytes32, hash_of_hash)
{
    for (const auto& [a, b] : pairs())
        EXPECT_EQ(std::hash<Hash>{}(Hash{a}), std::hash<Bytes32>{}(a));
}
