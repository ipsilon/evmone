// evmone: Fast Ethereum Virtual Machine implementation
// Copyright 2026 The evmone Authors.
// SPDX-License-Identifier: Apache-2.0

#include <evmone/vm_context.hpp>
#include <gtest/gtest.h>

using evmone::call_frame_fits;
using evmone::INTERNAL_MAX_MEMORY_SIZE;
using evmone::StackSpace;

namespace
{
constexpr int64_t MAX_WORDS = INTERNAL_MAX_MEMORY_SIZE / 32;
constexpr size_t SEGMENT_SIZE = evmone::VMContext::SEGMENT_SIZE;
constexpr size_t LARGE_SEGMENT_SIZE = evmone::VMContext::LARGE_SEGMENT_SIZE;
constexpr size_t MAX_CALL_FRAME_SIZE = StackSpace::SIZE + INTERNAL_MAX_MEMORY_SIZE;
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

void check_call_frame_fits(size_t size, int64_t gas)
{
    const auto expected = size >= StackSpace::SIZE &&
                          static_cast<int64_t>((size - StackSpace::SIZE) / 32) >= max_words(gas);
    EXPECT_EQ(call_frame_fits(size, gas), expected) << size << " " << gas;
}

/// Returns the least gas whose memory doesn't fit in @p size bytes after the stack space.
constexpr int64_t gas_beyond(size_t size) noexcept
{
    return memory_cost(static_cast<int64_t>((size - StackSpace::SIZE) / 32) + 1);
}

const uint8_t* call_frame_begin(evmone::ExecutionState& state) noexcept
{
    return reinterpret_cast<uint8_t*>(state.stack_space.bottom());
}

class vm_context : public testing::Test
{
protected:
    evmone::VMContext ctx;

    evmone::ExecutionState& acquire(int depth, int64_t gas)
    {
        return ctx.acquire_execution_state({.depth = depth, .gas = gas});
    }
};
}  // namespace

TEST(vm_context_call_frame_fits, exact)
{
    const size_t sizes[]{0, 32, StackSpace::SIZE - 32, StackSpace::SIZE, StackSpace::SIZE + 32,
        StackSpace::SIZE + 64, StackSpace::SIZE + 1024, SEGMENT_SIZE - StackSpace::SIZE,
        SEGMENT_SIZE, MAX_CALL_FRAME_SIZE - 32, MAX_CALL_FRAME_SIZE, LARGE_SEGMENT_SIZE};
    for (const auto size : sizes)
    {
        for (int64_t gas = 0; gas < 10'000; ++gas)
            check_call_frame_fits(size, gas);
        if (size >= StackSpace::SIZE)
        {
            check_call_frame_fits(size, gas_beyond(size) - 1);
            check_call_frame_fits(size, gas_beyond(size));
        }
        check_call_frame_fits(size, MAX_GAS);
    }

    for (int64_t n = 1; n <= MAX_WORDS; n += n / 64 + 1)
    {
        const auto size = StackSpace::SIZE + static_cast<size_t>(n) * 32;
        for (const auto gas : {memory_cost(n) - 1, memory_cost(n), memory_cost(n + 1) - 1,
                 memory_cost(n + 1), MAX_GAS})
            check_call_frame_fits(size, gas);
    }
}

TEST(vm_context_call_frame_fits, boundaries)
{
    EXPECT_FALSE(call_frame_fits(StackSpace::SIZE - 32, 0));
    EXPECT_TRUE(call_frame_fits(StackSpace::SIZE, 2));
    EXPECT_FALSE(call_frame_fits(StackSpace::SIZE, 3));
    EXPECT_TRUE(call_frame_fits(SEGMENT_SIZE, gas_beyond(SEGMENT_SIZE) - 1));
    EXPECT_FALSE(call_frame_fits(SEGMENT_SIZE, gas_beyond(SEGMENT_SIZE)));
    EXPECT_FALSE(call_frame_fits(MAX_CALL_FRAME_SIZE - 32, MAX_GAS));
    EXPECT_TRUE(call_frame_fits(MAX_CALL_FRAME_SIZE, MAX_GAS));
}

TEST_F(vm_context, first_call_frame_takes_segment)
{
    // The largest gas whose memory fits in the first segment.
    const auto gas = gas_beyond(SEGMENT_SIZE) - 1;
    auto& state = acquire(0, gas);
    const auto* const begin = call_frame_begin(state);
    EXPECT_EQ(state.memory.capacity(), SEGMENT_SIZE - StackSpace::SIZE);
    ctx.release_execution_state(state);

    // The segment is kept.
    auto& state2 = acquire(0, 0);
    EXPECT_EQ(call_frame_begin(state2), begin);
    ctx.release_execution_state(state2);
}

TEST_F(vm_context, first_call_frame_in_large_segment)
{
    auto& state = acquire(0, 0);
    const auto* const first = call_frame_begin(state);
    ctx.release_execution_state(state);

    for (const auto gas : {gas_beyond(SEGMENT_SIZE), MAX_GAS})
    {
        auto& large = acquire(0, gas);
        EXPECT_NE(call_frame_begin(large), first);
        EXPECT_EQ(large.memory.capacity(), LARGE_SEGMENT_SIZE - StackSpace::SIZE);
        ctx.release_execution_state(large);
    }
}

TEST_F(vm_context, nested_call_frame_after_memory)
{
    auto& caller = acquire(0, 0);
    caller.memory.grow(1024);
    const auto* const caller_end = caller.memory.end();

    // The callee's call frame starts at the end of the caller's memory; the rest is the
    // reservation.
    const auto available = SEGMENT_SIZE - StackSpace::SIZE - 1024;
    auto& callee = acquire(1, gas_beyond(available) - 1);
    EXPECT_EQ(call_frame_begin(callee), caller_end);
    EXPECT_EQ(callee.memory.capacity(), available - StackSpace::SIZE);
    ctx.release_execution_state(callee);

    // One more word of memory: the next segment, a large one, as the call frame is larger than
    // half of a segment.
    auto& callee2 = acquire(1, gas_beyond(available));
    EXPECT_NE(call_frame_begin(callee2), caller_end);
    EXPECT_EQ(callee2.memory.capacity(), LARGE_SEGMENT_SIZE - StackSpace::SIZE);
    ctx.release_execution_state(callee2);
    ctx.release_execution_state(caller);
}

TEST_F(vm_context, next_segment_holds_two_call_frames)
{
    // The caller leaves less than half of the first segment.
    auto& caller = acquire(0, gas_beyond(SEGMENT_SIZE) - 1);
    caller.memory.grow(SEGMENT_SIZE / 2);

    // A call frame that fits in half of a segment starts the next one, of SEGMENT_SIZE. The call
    // frame nested in it with the same gas fits after the largest memory the gas pays for.
    const auto gas = gas_beyond(SEGMENT_SIZE / 2) - 1;
    auto& callee = acquire(1, gas);
    EXPECT_EQ(callee.memory.capacity(), SEGMENT_SIZE - StackSpace::SIZE);
    callee.memory.grow(SEGMENT_SIZE / 2 - StackSpace::SIZE);
    auto& nested = acquire(2, gas);
    EXPECT_EQ(call_frame_begin(nested), callee.memory.end());
    ctx.release_execution_state(nested);
    ctx.release_execution_state(callee);

    // A larger call frame starts a large segment, which replaces the one of SEGMENT_SIZE.
    auto& large = acquire(1, gas + 1);
    EXPECT_EQ(large.memory.capacity(), LARGE_SEGMENT_SIZE - StackSpace::SIZE);
    ctx.release_execution_state(large);
    ctx.release_execution_state(caller);
}

TEST_F(vm_context, stack_spaces_fill_segment)
{
    // Call frames of stack space only fill the first segment.
    constexpr auto n = static_cast<int>(SEGMENT_SIZE / StackSpace::SIZE);
    std::vector<evmone::ExecutionState*> states;
    for (int d = 0; d < n; ++d)
    {
        auto& state = acquire(d, 0);
        states.push_back(&state);
        EXPECT_EQ(call_frame_begin(state),
            call_frame_begin(*states[0]) + static_cast<size_t>(d) * StackSpace::SIZE);
        EXPECT_EQ(
            state.memory.capacity(), SEGMENT_SIZE - static_cast<size_t>(d + 1) * StackSpace::SIZE);
    }
    const auto* const first = call_frame_begin(*states[0]);

    // The last call frame has no memory: 3 gas pays for a word, so it moves to the next segment.
    ctx.release_execution_state(*states.back());
    auto& last = acquire(n - 1, 3);
    EXPECT_NE(call_frame_begin(last), first + (n - 1) * StackSpace::SIZE);
    EXPECT_EQ(last.memory.capacity(), SEGMENT_SIZE - StackSpace::SIZE);
    const auto* const second = call_frame_begin(last);
    ctx.release_execution_state(last);
    states.back() = &acquire(n - 1, 0);

    // No space left even for the stack: the next segment, kept from before.
    auto& next = acquire(n, 0);
    EXPECT_EQ(call_frame_begin(next), second);
    ctx.release_execution_state(next);

    // The next segment is too small for the call frame: replaced with a large one.
    auto& large = acquire(n, MAX_GAS);
    EXPECT_EQ(large.memory.capacity(), LARGE_SEGMENT_SIZE - StackSpace::SIZE);
    ctx.release_execution_state(large);

    // The large segment is reused for a call frame that fits in a segment.
    auto& small = acquire(n, 0);
    EXPECT_EQ(small.memory.capacity(), LARGE_SEGMENT_SIZE - StackSpace::SIZE);
    ctx.release_execution_state(small);

    while (!states.empty())
    {
        ctx.release_execution_state(*states.back());
        states.pop_back();
    }
}

TEST_F(vm_context, nested_call_frames_with_max_gas)
{
    // A call frame whose gas pays for more than INTERNAL_MAX_MEMORY_SIZE needs MAX_CALL_FRAME_SIZE.
    // A large segment holds two: the callee's call frame fits after the caller's memory of
    // INTERNAL_MAX_MEMORY_SIZE.
    auto& caller = acquire(0, MAX_GAS);
    EXPECT_EQ(caller.memory.capacity(), LARGE_SEGMENT_SIZE - StackSpace::SIZE);
    caller.memory.grow(INTERNAL_MAX_MEMORY_SIZE);
    auto& callee = acquire(1, MAX_GAS);
    EXPECT_EQ(call_frame_begin(callee), caller.memory.end());
    EXPECT_EQ(callee.memory.capacity(), INTERNAL_MAX_MEMORY_SIZE);

    // One more word of memory: the next call frame starts the next large segment.
    callee.memory.grow(32);
    auto& next = acquire(2, MAX_GAS);
    EXPECT_NE(call_frame_begin(next), callee.memory.end());
    EXPECT_EQ(next.memory.capacity(), LARGE_SEGMENT_SIZE - StackSpace::SIZE);
    ctx.release_execution_state(next);
    ctx.release_execution_state(callee);
    ctx.release_execution_state(caller);
}
