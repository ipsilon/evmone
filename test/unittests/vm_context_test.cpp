// evmone: Fast Ethereum Virtual Machine implementation
// Copyright 2026 The evmone Authors.
// SPDX-License-Identifier: Apache-2.0

#include <evmone/vm_context.hpp>
#include <gtest/gtest.h>
#include <deque>

using namespace evmone;

namespace
{
/// The memory expansion cost of n words.
constexpr int64_t memory_cost(int64_t n) noexcept
{
    return 3 * n + n * n / 512;
}

const uint8_t* begin(const CallFrameSpace& frame) noexcept
{
    return reinterpret_cast<const uint8_t*>(frame.stack_bottom);
}

class vm_context : public testing::Test
{
    std::deque<Memory> memories;  // Keeps the addresses of the registered memories.

protected:
    VMContext ctx;

    CallFrameSpace enter() noexcept { return ctx.enter_call_frame({}); }

    /// Suspends the execution of the call frame with @p memory_size bytes of memory.
    void suspend(const CallFrameSpace& frame, size_t memory_size)
    {
        auto& memory = memories.emplace_back(frame.memory_data(), frame.memory_reservation);
        if (memory_size != 0)
            memory.grow(memory_size);
        *frame.innermost_memory = &memory;
    }
};
}  // namespace

TEST_F(vm_context, call_frame_size_gas)
{
    // One word more of memory and return data than in the least call frame costs over 2^28 gas,
    // whatever the split: the cost is convex, so the even split is the cheapest.
    constexpr auto n = int64_t{(MIN_CALL_FRAME_SIZE - STACK_SPACE_SIZE) / 32} + 1;
    EXPECT_GT(memory_cost(n / 2) + memory_cost(n - n / 2), int64_t{1} << 28);
}

TEST_F(vm_context, first_call_frame)
{
    const auto frame = enter();
    EXPECT_EQ(frame.memory_data(), begin(frame) + STACK_SPACE_SIZE);
    EXPECT_EQ(frame.memory_reservation, SEGMENT_SIZE - STACK_SPACE_SIZE);
    ctx.leave_call_frame(frame);

    const auto again = enter();
    EXPECT_EQ(begin(again), begin(frame));
    ctx.leave_call_frame(again);
}

TEST_F(vm_context, nested_call_frame)
{
    const auto caller = enter();

    // The callee's call frame starts at the end of the caller's memory if MIN_CALL_FRAME_SIZE is
    // left there; the rest of the segment is the reservation.
    constexpr auto max_size = SEGMENT_SIZE - STACK_SPACE_SIZE - MIN_CALL_FRAME_SIZE;
    for (const auto size : {size_t{0}, size_t{1024}, max_size})
    {
        suspend(caller, size);
        const auto callee = enter();
        EXPECT_EQ(begin(callee), caller.memory_data() + size);
        EXPECT_EQ(callee.memory_reservation, caller.memory_reservation - size - STACK_SPACE_SIZE);
        ctx.leave_call_frame(callee);
    }

    // Otherwise, it starts the next segment, which is kept.
    suspend(caller, max_size + 32);
    const auto next = enter();
    EXPECT_NE(begin(next), caller.memory_data() + max_size + 32);
    EXPECT_EQ(next.memory_reservation, SEGMENT_SIZE - STACK_SPACE_SIZE);
    ctx.leave_call_frame(next);

    suspend(caller, caller.memory_reservation);
    const auto again = enter();
    EXPECT_EQ(begin(again), begin(next));
    ctx.leave_call_frame(again);
    ctx.leave_call_frame(caller);
}

TEST_F(vm_context, many_segments)
{
    // The call frames of half of a segment: two in each segment.
    std::vector<CallFrameSpace> frames;
    for (size_t i = 0; i < 6; ++i)
    {
        const auto frame = enter();
        const auto odd = i % 2 != 0;
        EXPECT_EQ(frame.memory_reservation,
            (odd ? MIN_CALL_FRAME_SIZE : SEGMENT_SIZE) - STACK_SPACE_SIZE);
        if (odd)
        {
            EXPECT_EQ(begin(frame), begin(frames.back()) + MIN_CALL_FRAME_SIZE);
        }
        for (const auto& live : frames)
            EXPECT_NE(begin(frame), begin(live));
        suspend(frame, MIN_CALL_FRAME_SIZE - STACK_SPACE_SIZE);
        frames.push_back(frame);
    }

    // Leave the call frames in the last two segments and enter them again.
    for (size_t i = frames.size(); i-- > 2;)
        ctx.leave_call_frame(frames[i]);
    for (size_t i = 2; i < frames.size(); ++i)
    {
        const auto frame = enter();
        EXPECT_EQ(begin(frame), begin(frames[i]));
        suspend(frame, MIN_CALL_FRAME_SIZE - STACK_SPACE_SIZE);
    }
    for (size_t i = frames.size(); i-- > 0;)
        ctx.leave_call_frame(frames[i]);
}

TEST_F(vm_context, max_nested_executions)
{
    // The executions nested in one another have greater depths, so at most MAX_CALL_DEPTH + 1.
    std::vector<CallFrameSpace> frames;
    for (int i = 0; i <= MAX_CALL_DEPTH; ++i)
    {
        frames.push_back(enter());
        suspend(frames.back(), 32);
    }

    // Leaving a call frame makes its caller the innermost one again.
    for (; !frames.empty(); frames.pop_back())
    {
        ctx.leave_call_frame(frames.back());
        const auto again = enter();
        EXPECT_EQ(begin(again), begin(frames.back()));
        ctx.leave_call_frame(again);
    }
}
