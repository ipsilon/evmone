// evmone: Fast Ethereum Virtual Machine implementation
// Copyright 2026 The evmone Authors.
// SPDX-License-Identifier: Apache-2.0

#include <evmone/vm_context.hpp>
#include <gtest/gtest.h>
#include <csignal>

using evmone::call_frame_fits;
using evmone::CallFrameSpace;
using evmone::INTERNAL_MAX_MEMORY_SIZE;
using evmone::STACK_SPACE_SIZE;

namespace
{
constexpr int64_t MAX_WORDS = INTERNAL_MAX_MEMORY_SIZE / 32;
constexpr size_t SEGMENT_SIZE = evmone::VMContext::SEGMENT_SIZE;
constexpr size_t LARGE_SEGMENT_SIZE = evmone::VMContext::LARGE_SEGMENT_SIZE;
constexpr size_t MAX_CALL_FRAME_SIZE = evmone::VMContext::MAX_CALL_FRAME_SIZE;
constexpr int64_t MAX_GAS = std::numeric_limits<int64_t>::max();

/// The memory expansion cost of n words.
constexpr int64_t memory_cost(int64_t n) noexcept
{
    return 3 * n + n * n / 512;
}

/// Returns the least cost of the memory and the return data of n words together, each up to
/// MAX_WORDS, searched around the even split, where the cost without the rounding is least.
int64_t least_pair_cost(int64_t n) noexcept
{
    auto least = std::numeric_limits<int64_t>::max();
    for (auto a = std::max(n / 2 - 64, n - MAX_WORDS); a <= std::min(n / 2 + 64, MAX_WORDS); ++a)
        least = std::min(least, memory_cost(a) + memory_cost(n - a));
    return least;
}

/// Returns the largest gas whose call frame fits in @p size bytes.
int64_t max_gas(size_t size) noexcept
{
    int64_t lo = 0;
    int64_t hi = MAX_GAS;
    while (lo < hi)
    {
        const auto mid = hi - (hi - lo) / 2;
        if (call_frame_fits(size, mid))
            lo = mid;
        else
            hi = mid - 1;
    }
    return lo;
}

const uint8_t* begin(const CallFrameSpace& frame) noexcept
{
    return reinterpret_cast<const uint8_t*>(frame.stack_bottom);
}

/// Suspends the execution of the call frame with @p memory_size bytes of memory.
void suspend(const CallFrameSpace& frame, size_t memory_size) noexcept
{
    *frame.memory_end = frame.memory_data + memory_size;
}

class vm_context : public testing::Test
{
protected:
    evmone::VMContext ctx;

    CallFrameSpace enter(int64_t gas) noexcept { return ctx.enter_call_frame({.gas = gas}); }
};
}  // namespace

TEST(vm_context_call_frame_fits, sound_and_tight)
{
    // A call frame fits if the memory and the return data of one more word than its reservation
    // are unaffordable, and the check loses at most a few gas to the bound it uses.
    for (int64_t words = 0; words <= 2 * MAX_WORDS + 1; words += words / 64 + 1)
    {
        const auto size = STACK_SPACE_SIZE + static_cast<size_t>(words) * 32;
        const auto gas = max_gas(size);
        if (words >= 2 * MAX_WORDS)
        {
            EXPECT_EQ(gas, MAX_GAS) << words;
            continue;
        }
        const auto least = least_pair_cost(words + 1);
        EXPECT_LT(gas, least) << words;
        EXPECT_GE(gas, least - 4) << words;
    }
}

TEST(vm_context_call_frame_fits, boundaries)
{
    EXPECT_FALSE(call_frame_fits(STACK_SPACE_SIZE - 32, 0));
    EXPECT_TRUE(call_frame_fits(STACK_SPACE_SIZE, 1));
    EXPECT_FALSE(call_frame_fits(STACK_SPACE_SIZE, 3));
    EXPECT_FALSE(call_frame_fits(MAX_CALL_FRAME_SIZE - 32, MAX_GAS));
    EXPECT_TRUE(call_frame_fits(MAX_CALL_FRAME_SIZE, MAX_GAS));
}

TEST_F(vm_context, first_call_frame_takes_segment)
{
    const auto frame = enter(max_gas(SEGMENT_SIZE));
    EXPECT_EQ(frame.memory_reservation, SEGMENT_SIZE - STACK_SPACE_SIZE);
    ctx.leave_call_frame();

    // The segment is kept.
    const auto frame2 = enter(0);
    EXPECT_EQ(begin(frame2), begin(frame));
    ctx.leave_call_frame();
}

TEST_F(vm_context, first_call_frame_in_large_segment)
{
    const auto first = begin(enter(0));
    ctx.leave_call_frame();

    for (const auto gas : {max_gas(SEGMENT_SIZE) + 1, MAX_GAS})
    {
        const auto large = enter(gas);
        EXPECT_NE(begin(large), first);
        EXPECT_EQ(large.memory_reservation, LARGE_SEGMENT_SIZE - STACK_SPACE_SIZE);
        ctx.leave_call_frame();
    }
}

TEST_F(vm_context, nested_call_frame_after_memory)
{
    const auto caller = enter(0);
    suspend(caller, 1024);

    // The callee's call frame starts at the end of the caller's memory; the rest is the
    // reservation.
    const auto available = SEGMENT_SIZE - STACK_SPACE_SIZE - 1024;
    const auto callee = enter(max_gas(available));
    EXPECT_EQ(begin(callee), caller.memory_data + 1024);
    EXPECT_EQ(callee.memory_reservation, available - STACK_SPACE_SIZE);
    ctx.leave_call_frame();

    // With more gas: the next segment, a large one, as the call frame is larger than half of a
    // segment.
    const auto callee2 = enter(max_gas(available) + 1);
    EXPECT_NE(begin(callee2), caller.memory_data + 1024);
    EXPECT_EQ(callee2.memory_reservation, LARGE_SEGMENT_SIZE - STACK_SPACE_SIZE);
    ctx.leave_call_frame();
    ctx.leave_call_frame();
}

TEST_F(vm_context, next_segment_holds_two_call_frames)
{
    // The caller leaves less than half of the first segment.
    const auto caller = enter(max_gas(SEGMENT_SIZE));
    suspend(caller, SEGMENT_SIZE / 2);

    // A call frame that fits in half of a segment starts the next one, of SEGMENT_SIZE. The call
    // frame nested in it with the same gas fits after the largest memory the gas pays for.
    const auto gas = max_gas(SEGMENT_SIZE / 2);
    const auto callee = enter(gas);
    EXPECT_EQ(callee.memory_reservation, SEGMENT_SIZE - STACK_SPACE_SIZE);
    suspend(callee, SEGMENT_SIZE / 2 - STACK_SPACE_SIZE);
    const auto nested = enter(gas);
    EXPECT_EQ(begin(nested), callee.memory_data + SEGMENT_SIZE / 2 - STACK_SPACE_SIZE);
    ctx.leave_call_frame();
    ctx.leave_call_frame();

    // A larger call frame starts a large segment, which replaces the one of SEGMENT_SIZE.
    const auto large = enter(gas + 1);
    EXPECT_EQ(large.memory_reservation, LARGE_SEGMENT_SIZE - STACK_SPACE_SIZE);
    ctx.leave_call_frame();
    ctx.leave_call_frame();
}

TEST_F(vm_context, stack_spaces_fill_segment)
{
    // Call frames of stack space only fill the first segment.
    constexpr auto n = SEGMENT_SIZE / STACK_SPACE_SIZE;
    const auto first = enter(0);
    suspend(first, 0);
    for (size_t d = 1; d < n; ++d)
    {
        const auto frame = enter(0);
        EXPECT_EQ(begin(frame), begin(first) + d * STACK_SPACE_SIZE);
        EXPECT_EQ(frame.memory_reservation, SEGMENT_SIZE - (d + 1) * STACK_SPACE_SIZE);
        suspend(frame, 0);
    }

    // The last call frame has no memory: 3 gas pays for a word, so it moves to the next segment.
    ctx.leave_call_frame();
    const auto last = enter(3);
    EXPECT_NE(begin(last), begin(first) + (n - 1) * STACK_SPACE_SIZE);
    EXPECT_EQ(last.memory_reservation, SEGMENT_SIZE - STACK_SPACE_SIZE);
    const auto* const second = begin(last);
    ctx.leave_call_frame();
    suspend(enter(0), 0);

    // No space left even for the stack: the next segment, kept from before.
    EXPECT_EQ(begin(enter(0)), second);
    ctx.leave_call_frame();

    // The next segment is too small for the call frame: replaced with a large one.
    EXPECT_EQ(enter(MAX_GAS).memory_reservation, LARGE_SEGMENT_SIZE - STACK_SPACE_SIZE);
    ctx.leave_call_frame();

    // The large segment is reused for a call frame that fits in a segment.
    EXPECT_EQ(enter(0).memory_reservation, LARGE_SEGMENT_SIZE - STACK_SPACE_SIZE);
    ctx.leave_call_frame();

    for (size_t d = 0; d < n; ++d)
        ctx.leave_call_frame();
}

TEST_F(vm_context, nested_call_frames_with_max_gas)
{
    // A call frame whose gas pays for more than INTERNAL_MAX_MEMORY_SIZE of memory and of return
    // data needs MAX_CALL_FRAME_SIZE. A large segment holds two: the callee's call frame fits
    // after the caller's memory of INTERNAL_MAX_MEMORY_SIZE.
    const auto caller = enter(MAX_GAS);
    EXPECT_EQ(caller.memory_reservation, LARGE_SEGMENT_SIZE - STACK_SPACE_SIZE);
    suspend(caller, INTERNAL_MAX_MEMORY_SIZE);
    const auto callee = enter(MAX_GAS);
    EXPECT_EQ(begin(callee), caller.memory_data + INTERNAL_MAX_MEMORY_SIZE);

    // After the callee's memory of INTERNAL_MAX_MEMORY_SIZE, the next call frame starts the next
    // large segment.
    suspend(callee, INTERNAL_MAX_MEMORY_SIZE);
    const auto next = enter(MAX_GAS);
    EXPECT_NE(begin(next), callee.memory_data + INTERNAL_MAX_MEMORY_SIZE);
    EXPECT_EQ(next.memory_reservation, LARGE_SEGMENT_SIZE - STACK_SPACE_SIZE);
    ctx.leave_call_frame();
    ctx.leave_call_frame();
    ctx.leave_call_frame();
}

TEST_F(vm_context, too_many_nested_executions)
{
    // The executions nested in one another have greater depths, so at most MAX_CALL_DEPTH + 1.
    for (int i = 0; i <= evmone::MAX_CALL_DEPTH; ++i)
        suspend(enter(0), 0);
    EXPECT_DEATH(
        {
            // Exit on abort to write the coverage profile.
            std::signal(SIGABRT, [](int) { std::exit(EXIT_FAILURE); });
            (void)enter(0);
        },
        "evmone: too many nested executions");
    for (int i = 0; i <= evmone::MAX_CALL_DEPTH; ++i)
        ctx.leave_call_frame();
}
