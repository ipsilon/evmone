// evmone: Fast Ethereum Virtual Machine implementation
// Copyright 2026 The evmone Authors.
// SPDX-License-Identifier: Apache-2.0

#include <evmone/vm_context.hpp>
#include <gtest/gtest.h>

using evmone::frame_fits;
using evmone::MAX_MEMORY_SIZE;
using evmone::StackSpace;

namespace
{
constexpr int64_t MAX_WORDS = MAX_MEMORY_SIZE / 32;
constexpr size_t SEGMENT_SIZE = evmone::VMContext::SEGMENT_SIZE;
constexpr size_t LARGE_SEGMENT_SIZE = evmone::VMContext::LARGE_SEGMENT_SIZE;
constexpr size_t MAX_FRAME_SIZE = StackSpace::SIZE + MAX_MEMORY_SIZE;
constexpr int64_t MAX_GAS = std::numeric_limits<int64_t>::max();

/// The memory expansion cost of n words.
constexpr int64_t memory_cost(int64_t n) noexcept
{
    return 3 * n + n * n / 512;
}

/// Returns the largest number of words, at most MAX_WORDS, whose expansion cost is at most gas.
int64_t max_words(int64_t gas) noexcept
{
    int64_t lo = 0;
    int64_t hi = MAX_WORDS;
    while (lo < hi)
    {
        const auto mid = hi - (hi - lo) / 2;
        if (memory_cost(mid) <= gas)
            lo = mid;
        else
            hi = mid - 1;
    }
    return lo;
}

void check_frame_fits(size_t size, int64_t gas)
{
    const auto expected = size >= StackSpace::SIZE &&
                          static_cast<int64_t>((size - StackSpace::SIZE) / 32) >= max_words(gas);
    EXPECT_EQ(frame_fits(size, gas), expected) << size << " " << gas;
}

/// The memory of the words after the stack space in the size, and the least gas that pays for
/// one word more.
constexpr int64_t gas_beyond(size_t size) noexcept
{
    return memory_cost(static_cast<int64_t>((size - StackSpace::SIZE) / 32) + 1);
}

class vm_context : public testing::Test
{
protected:
    evmone::VMContext ctx;
    const evmc_host_interface host{};
    std::vector<evmc_message> msgs = std::vector<evmc_message>(1025);

    /// Enters the execution at the depth one below the innermost one, with the gas.
    evmone::ExecutionState& enter(int depth, int64_t gas)
    {
        auto& msg = msgs[static_cast<size_t>(depth)];
        msg = {.depth = depth, .gas = gas};
        return ctx.enter(msg, EVMC_OSAKA, host, nullptr, {});
    }
};
}  // namespace

TEST(vm_context_frame_fits, exact)
{
    const size_t sizes[]{0, 32, StackSpace::SIZE - 32, StackSpace::SIZE, StackSpace::SIZE + 32,
        StackSpace::SIZE + 64, StackSpace::SIZE + 1024, SEGMENT_SIZE - StackSpace::SIZE,
        SEGMENT_SIZE, MAX_FRAME_SIZE - 32, MAX_FRAME_SIZE, LARGE_SEGMENT_SIZE};
    for (const auto size : sizes)
    {
        for (int64_t gas = 0; gas < 10'000; ++gas)
            check_frame_fits(size, gas);
        if (size >= StackSpace::SIZE)
        {
            check_frame_fits(size, gas_beyond(size) - 1);
            check_frame_fits(size, gas_beyond(size));
        }
        check_frame_fits(size, MAX_GAS);
    }

    for (int64_t n = 1; n <= MAX_WORDS; n += n / 64 + 1)
    {
        const auto size = StackSpace::SIZE + static_cast<size_t>(n) * 32;
        for (const auto gas : {memory_cost(n) - 1, memory_cost(n), memory_cost(n + 1) - 1,
                 memory_cost(n + 1), MAX_GAS})
            check_frame_fits(size, gas);
    }
}

TEST(vm_context_frame_fits, boundaries)
{
    EXPECT_FALSE(frame_fits(StackSpace::SIZE - 32, 0));
    EXPECT_TRUE(frame_fits(StackSpace::SIZE, 2));
    EXPECT_FALSE(frame_fits(StackSpace::SIZE, 3));
    EXPECT_TRUE(frame_fits(SEGMENT_SIZE, gas_beyond(SEGMENT_SIZE) - 1));
    EXPECT_FALSE(frame_fits(SEGMENT_SIZE, gas_beyond(SEGMENT_SIZE)));
    EXPECT_FALSE(frame_fits(MAX_FRAME_SIZE - 32, MAX_GAS));
    EXPECT_TRUE(frame_fits(MAX_FRAME_SIZE, MAX_GAS));
}

TEST_F(vm_context, first_frame_takes_segment)
{
    // The largest gas whose memory fits in the first segment.
    const auto gas = gas_beyond(SEGMENT_SIZE) - 1;
    auto& state = enter(0, gas);
    const auto* const begin = reinterpret_cast<uint8_t*>(state.stack_space.bottom());
    EXPECT_EQ(state.memory.capacity(), SEGMENT_SIZE - StackSpace::SIZE);
    ctx.leave();

    // The segment is kept.
    EXPECT_EQ(reinterpret_cast<uint8_t*>(enter(0, 0).stack_space.bottom()), begin);
    ctx.leave();
}

TEST_F(vm_context, first_frame_in_large_segment)
{
    const auto* const first = reinterpret_cast<uint8_t*>(enter(0, 0).stack_space.bottom());
    ctx.leave();

    for (const auto gas : {gas_beyond(SEGMENT_SIZE), MAX_GAS})
    {
        auto& state = enter(0, gas);
        EXPECT_NE(reinterpret_cast<uint8_t*>(state.stack_space.bottom()), first);
        EXPECT_EQ(state.memory.capacity(), LARGE_SEGMENT_SIZE - StackSpace::SIZE);
        ctx.leave();
    }
}

TEST_F(vm_context, nested_frame_after_memory)
{
    auto& caller = enter(0, 0);
    caller.memory.grow(1024);
    const auto* const caller_end = caller.memory.end();

    // The callee's frame starts at the end of the caller's memory; the rest is the reservation.
    const auto available = SEGMENT_SIZE - StackSpace::SIZE - 1024;
    auto& callee = enter(1, gas_beyond(available) - 1);
    EXPECT_EQ(reinterpret_cast<uint8_t*>(callee.stack_space.bottom()), caller_end);
    EXPECT_EQ(callee.memory.capacity(), available - StackSpace::SIZE);
    ctx.leave();

    // One more word of memory: the next segment.
    auto& callee2 = enter(1, gas_beyond(available));
    EXPECT_NE(reinterpret_cast<uint8_t*>(callee2.stack_space.bottom()), caller_end);
    EXPECT_EQ(callee2.memory.capacity(), SEGMENT_SIZE - StackSpace::SIZE);
    ctx.leave();
    ctx.leave();
}

TEST_F(vm_context, stack_spaces_fill_segment)
{
    // Frames of stack space only fill the first segment.
    constexpr auto n = static_cast<int>(SEGMENT_SIZE / StackSpace::SIZE);
    const uint8_t* first = nullptr;
    for (int d = 0; d < n; ++d)
    {
        auto& state = enter(d, 0);
        const auto* const bottom = reinterpret_cast<uint8_t*>(state.stack_space.bottom());
        if (d == 0)
            first = bottom;
        EXPECT_EQ(bottom, first + static_cast<size_t>(d) * StackSpace::SIZE);
        EXPECT_EQ(
            state.memory.capacity(), SEGMENT_SIZE - static_cast<size_t>(d + 1) * StackSpace::SIZE);
    }

    // The last frame has no memory: 3 gas pays for a word, so it moves to the next segment.
    ctx.leave();
    auto& last = enter(n - 1, 3);
    EXPECT_NE(
        reinterpret_cast<uint8_t*>(last.stack_space.bottom()), first + (n - 1) * StackSpace::SIZE);
    EXPECT_EQ(last.memory.capacity(), SEGMENT_SIZE - StackSpace::SIZE);
    const auto* const second = reinterpret_cast<uint8_t*>(last.stack_space.bottom());
    ctx.leave();
    enter(n - 1, 0);

    // No space left even for the stack: the next segment, kept from before.
    auto& next = enter(n, 0);
    EXPECT_EQ(reinterpret_cast<uint8_t*>(next.stack_space.bottom()), second);
    ctx.leave();

    // The next segment is too small for the frame: replaced with a large one.
    auto& large = enter(n, MAX_GAS);
    EXPECT_EQ(large.memory.capacity(), LARGE_SEGMENT_SIZE - StackSpace::SIZE);
    ctx.leave();

    // The large segment is reused for a frame that fits in a segment.
    auto& small = enter(n, 0);
    EXPECT_EQ(small.memory.capacity(), LARGE_SEGMENT_SIZE - StackSpace::SIZE);
    ctx.leave();

    for (int d = n - 1; d >= 0; --d)
        ctx.leave();
}

TEST_F(vm_context, nested_frames_with_max_gas)
{
    // A frame whose gas pays for more than MAX_MEMORY_SIZE needs MAX_FRAME_SIZE. A large segment
    // holds two: the callee's frame fits after the caller's memory of MAX_MEMORY_SIZE.
    auto& caller = enter(0, MAX_GAS);
    EXPECT_EQ(caller.memory.capacity(), LARGE_SEGMENT_SIZE - StackSpace::SIZE);
    caller.memory.grow(MAX_MEMORY_SIZE);
    auto& callee = enter(1, MAX_GAS);
    EXPECT_EQ(reinterpret_cast<uint8_t*>(callee.stack_space.bottom()), caller.memory.end());
    EXPECT_EQ(callee.memory.capacity(), MAX_MEMORY_SIZE);

    // One more word of memory: the next frame starts the next large segment.
    callee.memory.grow(32);
    auto& next = enter(2, MAX_GAS);
    EXPECT_NE(reinterpret_cast<uint8_t*>(next.stack_space.bottom()), callee.memory.end());
    EXPECT_EQ(next.memory.capacity(), LARGE_SEGMENT_SIZE - StackSpace::SIZE);
    ctx.leave();
    ctx.leave();
    ctx.leave();
}
