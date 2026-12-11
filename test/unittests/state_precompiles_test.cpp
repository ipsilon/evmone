// evmone: Fast Ethereum Virtual Machine implementation
// Copyright 2023 The evmone Authors.
// SPDX-License-Identifier: Apache-2.0

#include <gtest/gtest.h>
#include <test/state/hash_utils.hpp>
#include <test/state/precompiles.hpp>

using namespace evmone;
using namespace evmone::state;

TEST(state_precompiles, is_precompile)
{
    for (auto r = std::to_underlying(Revision::FRONTIER); r <= std::to_underlying(Revision::MAX);
        ++r)
    {
        const auto rev = static_cast<Revision>(r);

        EXPECT_FALSE(is_precompile(rev, 0x00_address));

        // Frontier:
        EXPECT_TRUE(is_precompile(rev, 0x01_address));
        EXPECT_TRUE(is_precompile(rev, 0x02_address));
        EXPECT_TRUE(is_precompile(rev, 0x03_address));
        EXPECT_TRUE(is_precompile(rev, 0x04_address));

        // Byzantium:
        EXPECT_EQ(is_precompile(rev, 0x05_address), rev >= Revision::BYZANTIUM);
        EXPECT_EQ(is_precompile(rev, 0x06_address), rev >= Revision::BYZANTIUM);
        EXPECT_EQ(is_precompile(rev, 0x07_address), rev >= Revision::BYZANTIUM);
        EXPECT_EQ(is_precompile(rev, 0x08_address), rev >= Revision::BYZANTIUM);

        // Istanbul:
        EXPECT_EQ(is_precompile(rev, 0x09_address), rev >= Revision::ISTANBUL);

        // Cancun:
        EXPECT_EQ(is_precompile(rev, 0x0a_address), rev >= Revision::CANCUN);

        // Prague:
        EXPECT_EQ(is_precompile(rev, 0x0b_address), rev >= Revision::PRAGUE);
        EXPECT_EQ(is_precompile(rev, 0x0c_address), rev >= Revision::PRAGUE);
        EXPECT_EQ(is_precompile(rev, 0x0d_address), rev >= Revision::PRAGUE);
        EXPECT_EQ(is_precompile(rev, 0x0e_address), rev >= Revision::PRAGUE);
        EXPECT_EQ(is_precompile(rev, 0x0f_address), rev >= Revision::PRAGUE);
        EXPECT_EQ(is_precompile(rev, 0x10_address), rev >= Revision::PRAGUE);
        EXPECT_EQ(is_precompile(rev, 0x11_address), rev >= Revision::PRAGUE);

        // Osaka:
        EXPECT_EQ(is_precompile(rev, 0x0100_address), rev >= Revision::OSAKA);

        // Future?
        EXPECT_FALSE(is_precompile(rev, 0x12_address));
        EXPECT_FALSE(is_precompile(rev, 0x13_address));
        EXPECT_FALSE(is_precompile(rev, 0x14_address));
        EXPECT_FALSE(is_precompile(rev, 0x15_address));
        EXPECT_FALSE(is_precompile(rev, 0x16_address));
        EXPECT_FALSE(is_precompile(rev, 0x17_address));
    }
}
