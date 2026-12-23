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

/// An execution, which waits for a call with memory_size bytes of memory, in its call frame.
struct CallFrame
{
    static constexpr evmc_message MSG{};

    CallFrameSpace space;
    ExecutionState state{space, MSG, {}, evmc::Host::get_interface(), nullptr, {}};

    explicit CallFrame(VMContext& ctx, size_t memory_size = 0) : space{ctx.enter_call_frame(MSG)}
    {
        if (memory_size != 0)
            state.memory.grow(memory_size);
    }

    [[nodiscard]] const uint8_t* begin() const noexcept
    {
        return reinterpret_cast<const uint8_t*>(space.stack_bottom);
    }
};

class vm_context : public testing::Test
{
protected:
    VMContext ctx;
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
    const uint8_t* begin = nullptr;
    {
        const CallFrame frame{ctx};
        begin = frame.begin();
        EXPECT_EQ(frame.space.memory_data(), begin + STACK_SPACE_SIZE);
        EXPECT_EQ(frame.space.memory_reservation, SEGMENT_SIZE - STACK_SPACE_SIZE);
    }
    EXPECT_EQ(CallFrame{ctx}.begin(), begin);
}

TEST_F(vm_context, nested_call_frame)
{
    // The callee's call frame starts at the end of the caller's memory if MIN_CALL_FRAME_SIZE is
    // left there; the rest of the segment is the reservation.
    constexpr auto reservation = SEGMENT_SIZE - STACK_SPACE_SIZE;
    constexpr auto max_size = reservation - MIN_CALL_FRAME_SIZE;
    for (const auto size : {size_t{0}, size_t{1024}, max_size})
    {
        const CallFrame caller{ctx, size};
        const CallFrame callee{ctx};
        EXPECT_EQ(callee.begin(), caller.space.memory_data() + size);
        EXPECT_EQ(callee.space.memory_reservation, reservation - size - STACK_SPACE_SIZE);
    }

    // Otherwise, it starts the next segment, which is kept.
    const uint8_t* next = nullptr;
    {
        const CallFrame caller{ctx, max_size + 32};
        const CallFrame callee{ctx};
        next = callee.begin();
        EXPECT_NE(next, caller.space.memory_data() + max_size + 32);
        EXPECT_EQ(callee.space.memory_reservation, reservation);
    }
    const CallFrame caller{ctx, reservation};
    EXPECT_EQ(CallFrame{ctx}.begin(), next);
}

TEST_F(vm_context, many_segments)
{
    // The call frames of half of a segment: two in each segment.
    constexpr auto memory_size = MIN_CALL_FRAME_SIZE - STACK_SPACE_SIZE;
    std::deque<CallFrame> frames;
    std::vector<const uint8_t*> begins;
    for (size_t i = 0; i < 6; ++i)
    {
        const auto& frame = frames.emplace_back(ctx, memory_size);
        const auto odd = i % 2 != 0;
        EXPECT_EQ(frame.space.memory_reservation,
            (odd ? MIN_CALL_FRAME_SIZE : SEGMENT_SIZE) - STACK_SPACE_SIZE);
        if (odd)
        {
            EXPECT_EQ(frame.begin(), begins.back() + MIN_CALL_FRAME_SIZE);
        }
        for (const auto* const live : begins)
            EXPECT_NE(frame.begin(), live);
        begins.push_back(frame.begin());
    }

    // Leave the call frames in the last two segments and enter them again.
    while (frames.size() > 2)
        frames.pop_back();
    for (size_t i = 2; i < begins.size(); ++i)
        EXPECT_EQ(frames.emplace_back(ctx, memory_size).begin(), begins[i]);
    while (!frames.empty())
        frames.pop_back();
}

TEST_F(vm_context, max_nested_executions)
{
    // The executions nested in one another have greater depths, so at most MAX_CALL_DEPTH + 1.
    std::deque<CallFrame> frames;
    for (int i = 0; i <= MAX_CALL_DEPTH; ++i)
        frames.emplace_back(ctx, 32);

    // Leaving a call frame makes its caller the innermost one again.
    while (!frames.empty())
    {
        const auto* const begin = frames.back().begin();
        frames.pop_back();
        EXPECT_EQ(CallFrame{ctx}.begin(), begin);
    }
}
