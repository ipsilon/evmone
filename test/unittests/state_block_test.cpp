// evmone: Fast Ethereum Virtual Machine implementation
// Copyright 2023 The evmone Authors.
// SPDX-License-Identifier: Apache-2.0

#include <gtest/gtest.h>
#include <test/state/state.hpp>
#include <test/utils/blob_schedule.hpp>

using namespace evmone;
using namespace evmone::state;
using namespace evmone::test;
using namespace intx::literals;

TEST(state_block, blob_gas_price)
{
    static constexpr uint64_t TARGET_BLOB_GAS_PER_BLOCK_CANCUN = 0x60000;

    const auto blob_params = get_blob_params(Revision::CANCUN);
    EXPECT_EQ(compute_blob_gas_price(blob_params, 0), 1);
    EXPECT_EQ(compute_blob_gas_price(blob_params, 1), 1);
    EXPECT_EQ(compute_blob_gas_price(blob_params, TARGET_BLOB_GAS_PER_BLOCK_CANCUN), 1);
    EXPECT_EQ(compute_blob_gas_price(blob_params, TARGET_BLOB_GAS_PER_BLOCK_CANCUN * 2), 1);
    EXPECT_EQ(compute_blob_gas_price(blob_params, TARGET_BLOB_GAS_PER_BLOCK_CANCUN * 7), 2);

    EXPECT_EQ(compute_blob_gas_price(blob_params, 10'000'000), 19);
    EXPECT_EQ(compute_blob_gas_price(blob_params, 100'000'000), 10203769476395);

    // Close to the computation overflowing:
    EXPECT_EQ(compute_blob_gas_price(blob_params, 400'000'000),
        10840331274704280429132033759016842817414750029778539_u256);
}

TEST(state_block, blob_gas_price_prague)
{
    static constexpr uint64_t TARGET_BLOB_GAS_PER_BLOCK_PRAGUE = 0xc0000;

    const auto blob_params = get_blob_params(Revision::PRAGUE);
    EXPECT_EQ(compute_blob_gas_price(blob_params, 0), 1);
    EXPECT_EQ(compute_blob_gas_price(blob_params, 1), 1);
    EXPECT_EQ(compute_blob_gas_price(blob_params, TARGET_BLOB_GAS_PER_BLOCK_PRAGUE), 1);
    EXPECT_EQ(compute_blob_gas_price(blob_params, TARGET_BLOB_GAS_PER_BLOCK_PRAGUE * 2), 1);
    EXPECT_EQ(compute_blob_gas_price(blob_params, TARGET_BLOB_GAS_PER_BLOCK_PRAGUE * 7), 3);

    EXPECT_EQ(compute_blob_gas_price(blob_params, 10'000'000), 7);
    EXPECT_EQ(compute_blob_gas_price(blob_params, 100'000'000), 470442149);

    // Close to the computation overflowing:
    EXPECT_EQ(
        compute_blob_gas_price(blob_params, 400'000'000), 48980690787953896757236758600209812_u256);
}

TEST(state_block, excess_blob_gas_osaka)
{
    const auto blob_params = get_blob_params(Revision::OSAKA);
    const auto excess = [&](uint64_t base_fee) {
        return calc_excess_blob_gas(Revision::OSAKA, blob_params, 6 * GAS_PER_BLOB, 0, base_fee, 1);
    };

    EXPECT_EQ(excess(16), 0u);
    EXPECT_EQ(excess(17), 2u * GAS_PER_BLOB);

    // The execution cost of a blob reaches 2^64 at a base fee of 2^51 (EIP-7918).
    constexpr auto boundary = uint64_t{1} << 51;
    EXPECT_EQ(excess(boundary - 1), 2u * GAS_PER_BLOB);
    EXPECT_EQ(excess(boundary), 2u * GAS_PER_BLOB);
    EXPECT_EQ(excess(boundary + 1), 2u * GAS_PER_BLOB);
    EXPECT_EQ(excess(uint64_t{1} << 63), 2u * GAS_PER_BLOB);
}
