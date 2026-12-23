// evmone: Fast Ethereum Virtual Machine implementation
// Copyright 2020 The evmone Authors.
// SPDX-License-Identifier: Apache-2.0

#include <evmone/execution_state.hpp>
#include <gtest/gtest.h>
#include <csignal>

TEST(execution_state, memory_view)
{
    // Not zeros, to check that the growth zeroes the memory.
    alignas(evmone::CALL_FRAME_ALIGNMENT) uint8_t data[64];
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

TEST(execution_state, memory_growth_moves_return_data)
{
    // The return data lies after the memory, in its reservation. The growth over it moves it to the
    // end of the reservation.
    alignas(evmone::CALL_FRAME_ALIGNMENT) uint8_t data[128];
    std::memset(data, 0xff, sizeof(data));
    const evmone::bytes return_data(32, 0xab);
    std::ranges::copy(return_data, &data[64]);
    evmone::Memory memory{data, sizeof(data)};
    memory.set_return_data({&data[64], return_data.size()});
    EXPECT_EQ(memory.capacity(), 64);

    memory.grow(64);
    EXPECT_EQ(memory.return_data().data(), &data[64]);

    memory.grow(96);
    EXPECT_EQ(memory.return_data().data(), &data[128 - return_data.size()]);
    EXPECT_EQ(memory.return_data(), return_data);
    EXPECT_EQ(memory.capacity(), 128 - return_data.size());
    EXPECT_EQ(evmone::bytes_view(&memory[0], memory.size()), evmone::bytes(96, 0));

    memory.set_return_data({});
    EXPECT_EQ(memory.capacity(), 128);
}

TEST(execution_state, memory_empty_return_data)
{
    // The host may return the empty output with any pointer, e.g. of the call input in the memory.
    alignas(evmone::CALL_FRAME_ALIGNMENT) uint8_t data[128];
    evmone::Memory memory{data, sizeof(data)};
    memory.grow(32);
    memory.set_return_data(evmone::bytes_view{data, sizeof(data)}.substr(0, 0));
    EXPECT_TRUE(memory.return_data().empty());
    EXPECT_EQ(memory.capacity(), 128);
}

TEST(execution_state, memory_growth_no_room_for_return_data)
{
    // The memory alone fits in the reservation, but not together with the return data.
    alignas(evmone::CALL_FRAME_ALIGNMENT) uint8_t data[128]{};
    evmone::Memory memory{data, sizeof(data)};
    memory.set_return_data({&data[64], 32});
    EXPECT_DEATH(
        {
            // Exit on abort to write the coverage profile.
            std::signal(SIGABRT, [](int) { std::exit(EXIT_FAILURE); });
            memory.grow(128);
        },
        "evmone: EVM memory too large");
}
