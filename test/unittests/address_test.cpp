// evmone: Fast Ethereum Virtual Machine implementation
// Copyright 2026 The evmone Authors.
// SPDX-License-Identifier: Apache-2.0

#include <evmc/evmc.hpp>
#include <evmone/common.hpp>
#include <gtest/gtest.h>
#include <random>

using evmone::Address;

static_assert(sizeof(Address) == 20);
static_assert(alignof(Address) == 4);

namespace
{
constexpr Address A{{0x01, 0x02}};
constexpr Address B{{0x02, 0x01}};
static_assert(A == Address{{0x01, 0x02}} && A != B && A < B && B > A);

/// Returns pairs of addresses: random ones, ones that differ in a single byte, and an equal pair.
std::vector<std::pair<Address, Address>> pairs()
{
    std::mt19937 gen{1};  // NOLINT(bugprone-random-generator-seed)
    std::uniform_int_distribution<int> byte{0, 255};
    const auto random_address = [&] {
        Address a;
        for (auto& b : a.bytes)
            b = static_cast<uint8_t>(byte(gen));
        return a;
    };

    std::vector<std::pair<Address, Address>> v;
    v.reserve(100 + sizeof(Address) + 1);
    for (int i = 0; i < 100; ++i)
        v.emplace_back(random_address(), random_address());
    for (size_t i = 0; i < sizeof(Address); ++i)
    {
        const auto a = random_address();
        auto b = a;
        b.bytes[i] = static_cast<uint8_t>(b.bytes[i] + 1);
        v.emplace_back(a, b);
    }
    const auto a = random_address();
    v.emplace_back(a, a);
    return v;
}
}  // namespace

TEST(address, equality_and_hash)
{
    for (const auto& [a, b] : pairs())
    {
        const auto equal_bytes = std::ranges::equal(a.bytes, b.bytes);
        EXPECT_EQ(a == b, equal_bytes);
        EXPECT_EQ(std::hash<Address>{}(a) == std::hash<Address>{}(b), equal_bytes);
    }
}

TEST(address, ordering)
{
    for (const auto& [a, b] : pairs())
    {
        EXPECT_EQ(a <=> b, std::lexicographical_compare_three_way(std::begin(a.bytes),
                               std::end(a.bytes), std::begin(b.bytes), std::end(b.bytes)));
    }
}

TEST(address, hash_of_evmc_address)
{
    if constexpr (sizeof(size_t) != sizeof(uint64_t) || std::endian::native != std::endian::little)
        GTEST_SKIP() << "the hashes are the same only on 64-bit little-endian targets";

    const auto evmc_hash = [](const Address& x) {
        return std::hash<evmc::address>{}(std::bit_cast<evmc::address>(x));
    };
    for (const auto& [a, b] : pairs())
    {
        EXPECT_EQ(std::hash<Address>{}(a), evmc_hash(a));
        EXPECT_EQ(std::hash<Address>{}(b), evmc_hash(b));
    }
}

TEST(address, hash_in_constant_evaluation)
{
    static constexpr Address C{
        {1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17, 18, 19, 20}};
    static constexpr auto HASH = std::hash<Address>{}(C);
    // The volatile pointer keeps the optimizer from computing the hash at compile time.
    const Address* const volatile c = &C;
    EXPECT_EQ(std::hash<Address>{}(*c), HASH);
}
