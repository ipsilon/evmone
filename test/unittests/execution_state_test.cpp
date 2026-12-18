// evmone: Fast Ethereum Virtual Machine implementation
// Copyright 2020 The evmone Authors.
// SPDX-License-Identifier: Apache-2.0

#include <evmone/execution_state.hpp>
#include <gtest/gtest.h>
#include <type_traits>

static_assert(!std::is_move_constructible_v<evmone::ExecutionState>);
static_assert(!std::is_move_assignable_v<evmone::ExecutionState>);

TEST(execution_state, memory_view)
{
    // Not zeros, to check that the growth zeroes the memory.
    alignas(32) uint8_t data[64];
    std::memset(data, 0xff, sizeof(data));
    evmone::Memory memory{data, sizeof(data)};
    memory.grow(32);

    const evmone::bytes_view view{&memory[0], memory.size()};
    ASSERT_EQ(view.size(), 32);
    EXPECT_EQ(view[0], 0x00);
    EXPECT_EQ(view[1], 0x00);
    EXPECT_EQ(view[2], 0x00);

    memory[0] = 0xc0;
    memory[2] = 0xc2;
    ASSERT_EQ(view.size(), 32);
    EXPECT_EQ(view[0], 0xc0);
    EXPECT_EQ(view[1], 0x00);
    EXPECT_EQ(view[2], 0xc2);
}
