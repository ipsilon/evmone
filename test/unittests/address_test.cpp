// evmone: Fast Ethereum Virtual Machine implementation
// Copyright 2026 The evmone Authors.
// SPDX-License-Identifier: Apache-2.0

#include <evmc/evmc.hpp>
#include <evmone/common.hpp>
#include <gtest/gtest.h>
#include <random>
#include <vector>

using evmone::Address;

namespace
{
constexpr Address A{{0x01, 0x02}};
constexpr Address B{{0x01, 0x03}};
static_assert(A == A && A != B && A < B && B > A);
static_assert(std::hash<Address>{}(A) != std::hash<Address>{}(B));

/// Returns pairs of addresses: random ones, and ones that differ in a single byte, the first and
/// the last of a word included.
std::vector<std::pair<Address, Address>> pairs()
{
    std::mt19937 gen{1};  // NOLINT(cert-msc32-c,cert-msc51-cpp)
    std::uniform_int_distribution<int> byte{0, 255};
    const auto random_address = [&] {
        Address a;
        for (auto& b : a.bytes)
            b = static_cast<uint8_t>(byte(gen));
        return a;
    };

    std::vector<std::pair<Address, Address>> v;
    for (int i = 0; i < 100; ++i)
        v.emplace_back(random_address(), random_address());
    for (size_t i = 0; i < sizeof(Address); ++i)
    {
        const auto a = random_address();
        auto b = a;
        b.bytes[i] = static_cast<uint8_t>(b.bytes[i] + 1);
        v.emplace_back(a, b);
        v.emplace_back(b, a);
        v.emplace_back(a, a);
    }
    return v;
}
}  // namespace

TEST(address, compare_like_evmc)
{
    for (const auto& [a, b] : pairs())
    {
        const auto x = std::bit_cast<evmc::address>(a);
        const auto y = std::bit_cast<evmc::address>(b);
        EXPECT_EQ(a == b, x == y);
        EXPECT_EQ(a < b, x < y);
        EXPECT_EQ(a > b, y < x);
        EXPECT_EQ(std::hash<Address>{}(a) == std::hash<Address>{}(b), a == b);
    }
}

TEST(address, hash_in_constant_evaluation)
{
    // The constant evaluation assembles the words from the bytes instead of loading them.
    static constexpr Address C{
        {1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17, 18, 19, 20}};
    static constexpr auto HASH = std::hash<Address>{}(C);
    const std::vector v{C};
    EXPECT_EQ(std::hash<Address>{}(v[0]), HASH);
}
