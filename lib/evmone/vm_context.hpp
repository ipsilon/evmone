// evmone: Fast Ethereum Virtual Machine implementation
// Copyright 2026 The evmone Authors.
// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "constants.hpp"
#include "execution_state.hpp"

namespace evmone
{
/// Returns true if the call frame of an execution with @p gas fits in @p size bytes: its stack
/// space and the largest EVM memory the gas can pay for, up to MAX_MEMORY_SIZE.
[[nodiscard]] constexpr bool call_frame_fits(size_t size, int64_t gas) noexcept
{
    if (size < StackSpace::SIZE)
        return false;

    const auto words = uint64_t{(size - StackSpace::SIZE) / 32};

    // The memory cost grows with the size: the largest affordable memory fits in the words
    // if one more word is unaffordable.
    const auto n = words + 1;
    const auto cost = static_cast<int64_t>(3 * n + n * n / 512);
    return cost > gas || words >= MAX_MEMORY_SIZE / 32;
}

/// A segment: memory for the call frames of executions, uninitialized.
class Segment
{
    static constexpr std::align_val_t ALIGNMENT{32};

    struct Deleter
    {
        void operator()(uint8_t* p) const noexcept { ::operator delete[](p, ALIGNMENT); }
    };

    std::unique_ptr<uint8_t[], Deleter> m_data;

    size_t m_size;

public:
    /// Allocates a segment of @p size bytes, a multiple of 32.
    explicit Segment(size_t size) noexcept
      : m_data{static_cast<uint8_t*>(::operator new[](size, ALIGNMENT, std::nothrow))}, m_size{size}
    {
        assert(size % 32 == 0);
        abort_unless(m_data != nullptr, "out of memory");
        // The executions unpoison their stack spaces and memories while they run.
        asan_poison(m_data.get(), size);
    }

    /// Returns the pointer to the segment's memory, aligned to 32 bytes.
    [[nodiscard]] uint8_t* data() const noexcept { return m_data.get(); }

    /// Returns the size of the segment in bytes.
    [[nodiscard]] size_t size() const noexcept { return m_size; }
};

/// The VM context: the resources reused by executions, the execution states of all call depths
/// and the segments for their EVM stacks and memories.
///
/// An execution's call frame holds its EVM stack space and then the reservation of its EVM memory:
/// the rest of the segment. The call frame starts where the memory of the execution it is nested
/// in currently ends, which doesn't change before the nested execution ends. If the largest memory
/// the gas can pay for doesn't fit, the call frame starts the next segment, allocated as needed
/// with room for two such call frames, so that the call frame of a nested execution with as much
/// gas fits after it. The segments are kept until the context is destroyed, except that a segment
/// too small for a call frame is replaced with a large one.
class VMContext
{
public:
    /// The size of a segment, and of the first one, allocated with the context. The call frame of
    /// an execution with 2^24 gas (the transaction gas limit cap of EIP-7825) needs 2.8 MiB,
    /// with about 134M gas half of a segment.
    static constexpr size_t SEGMENT_SIZE = size_t{16} << 20;

    /// The size of a segment for a call frame larger than half of SEGMENT_SIZE. It holds two of the
    /// largest call frames.
    static constexpr size_t LARGE_SEGMENT_SIZE = 2 * (StackSpace::SIZE + MAX_MEMORY_SIZE);

private:
    /// The execution state of a call depth and the call frame it is nested in.
    struct CallFrame
    {
        ExecutionState state;

        /// The call frame of the execution this one is nested in, or the root call frame.
        CallFrame* caller = nullptr;
    };

    /// The root call frame, of no execution, whose empty memory reserves the first segment, and
    /// then the call frames of the call depths.
    std::vector<CallFrame> m_call_frames;

    /// The call frame of the call depth 0, after the root call frame.
    CallFrame* m_depth_0_call_frame = nullptr;

    std::vector<Segment> m_segments;

    /// The call frame of the innermost execution, or the root call frame.
    CallFrame* m_top = nullptr;

    /// Creates the missing call frames up to the call depth.
    EVMC_EXPORT void create_call_frames(size_t depth) noexcept;

    /// Returns the beginning and the size of the segment following the one of the innermost
    /// call frame, large enough for the call frame of an execution with @p gas, allocated if
    /// needed.
    EVMC_EXPORT std::pair<uint8_t*, size_t> use_next_segment(int64_t gas) noexcept;

public:
    EVMC_EXPORT VMContext() noexcept;

    VMContext(const VMContext&) = delete;
    VMContext& operator=(const VMContext&) = delete;

    /// Acquires the execution state of the message depth, creating it if needed, with the stack
    /// space and memory in a new call frame. Requires msg.depth ≤ MAX_CALL_DEPTH and, for
    /// an execution nested in another, greater than the depth of the innermost execution.
    [[nodiscard, gnu::always_inline]] ExecutionState& acquire_execution_state(
        const evmc_message& msg) noexcept
    {
        const auto depth = static_cast<size_t>(msg.depth);
        abort_unless(depth <= MAX_CALL_DEPTH, "call depth above 1024");
        // Capacity is sufficient for all possible depths, so no reallocation happens.
        assert(m_call_frames.capacity() >= MAX_CALL_DEPTH + 2);
        auto* const call_frame = m_depth_0_call_frame + depth;
        // Optimization: check with pointers.
        if (call_frame >= std::to_address(m_call_frames.end()))
            create_call_frames(depth);
        abort_unless(call_frame > m_top, "nested execution at the same or lower depth");

        auto& caller_memory = m_top->state.memory;
        auto* begin = caller_memory.end();
        auto available = caller_memory.capacity() - caller_memory.size();
        if (!call_frame_fits(available, msg.gas)) [[unlikely]]
            std::tie(begin, available) = use_next_segment(msg.gas);
        assert(call_frame_fits(available, msg.gas));

        call_frame->caller = m_top;
        m_top = call_frame;

        auto& state = call_frame->state;
        asan_unpoison(begin, StackSpace::SIZE);
        // The stack items are not initialized: a stack slot is written before it is read.
        state.stack_space = StackSpace{reinterpret_cast<uint256*>(begin)};
        state.memory = Memory{begin + StackSpace::SIZE, available - StackSpace::SIZE};
        return state;
    }

    /// Releases the execution state with its call frame.
    /// Requires the state of the innermost execution: the last acquired, not yet released.
    void release_execution_state(ExecutionState& state) noexcept
    {
        assert(&state == &m_top->state);
        asan_poison(state.stack_space.bottom(), StackSpace::SIZE + state.memory.size());
        m_top = m_top->caller;
    }
};
}  // namespace evmone
