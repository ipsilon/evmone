// evmone: Fast Ethereum Virtual Machine implementation
// Copyright 2026 The evmone Authors.
// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "constants.hpp"
#include "execution_state.hpp"

namespace evmone
{
/// The size of the EVM stack space of a call frame.
constexpr size_t STACK_SPACE_SIZE = STACK_LIMIT * sizeof(uint256);

/// Returns true if the call frame of an execution with @p gas fits in @p size bytes: its stack
/// space and the largest EVM memory and return data the gas can pay for together, each up to
/// INTERNAL_MAX_MEMORY_SIZE.
[[nodiscard]] constexpr bool call_frame_fits(size_t size, int64_t gas) noexcept
{
    if (size < STACK_SPACE_SIZE)
        return false;

    const auto words = uint64_t{(size - STACK_SPACE_SIZE) / 32};

    // The memory cost of n words is 3n + n^2 / 512, rounded down. The memory and the return data of
    // a + b = n words cost more than 3n + (a^2 + b^2) / 512 - 2, at least 3n + n^2 / 1024 - 2:
    // they fit in the words if this is not less than the gas with n = words + 1.
    const auto n = words + 1;
    const auto cost_bound = static_cast<int64_t>(3 * n + n * n / 1024) - 2;
    return cost_bound >= gas || words >= 2 * INTERNAL_MAX_MEMORY_SIZE / 32;
}

/// A segment: memory for the call frames of executions, uninitialized.
class Segment
{
    static constexpr std::align_val_t ALIGNMENT{CALL_FRAME_ALIGNMENT};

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
    }

    /// Returns the pointer to the segment's memory, aligned to CALL_FRAME_ALIGNMENT.
    [[nodiscard]] uint8_t* data() const noexcept { return m_data.get(); }

    /// Returns the size of the segment in bytes.
    [[nodiscard]] size_t size() const noexcept { return m_size; }
};

/// The VM context: the resources reused by executions, the segments for the EVM stacks and
/// memories of their call frames, which it lends to the execution states.
///
/// A call frame holds the EVM stack space and then the reservation of the EVM memory: the rest of
/// the segment. A nested call frame starts where the memory of the call frame it is nested in
/// ends, as reported by ExecutionState::suspend_call_frame(), which doesn't change before the
/// nested execution ends. If the largest memory and return data the gas can pay for don't fit,
/// the call frame starts the next segment, allocated as needed with room for two such call frames,
/// so that the call frame of a nested execution with as much gas fits after it. The segments are
/// kept until the context is destroyed, except that a segment too small for a call frame is
/// replaced with a large one.
class VMContext
{
public:
    /// The size of a segment, and of the first one, allocated with the context. The call frame of
    /// an execution with 2^24 gas (the transaction gas limit cap of EIP-7825) needs 4 MiB,
    /// with about 67M gas half of a segment.
    static constexpr size_t SEGMENT_SIZE = size_t{16} << 20;

    /// The size of the largest call frame.
    static constexpr size_t MAX_CALL_FRAME_SIZE = STACK_SPACE_SIZE + 2 * INTERNAL_MAX_MEMORY_SIZE;

    /// The size of a segment for a call frame larger than half of SEGMENT_SIZE. It holds two of the
    /// largest call frames.
    static constexpr size_t LARGE_SEGMENT_SIZE = 2 * MAX_CALL_FRAME_SIZE;

private:
    /// The record of a call frame.
    struct CallFrame
    {
        /// The end of the memory, reported before a nested call, null before.
        uint8_t* memory_end = nullptr;

        /// The end of the memory reservation, the end of the segment.
        uint8_t* reservation_end = nullptr;
    };

    std::vector<Segment> m_segments;

    /// The root record, of no execution, whose memory is empty in the first segment, and then the
    /// records of the call frames in the nesting order of the executions.
    std::array<CallFrame, MAX_CALL_DEPTH + 2> m_call_frames;

    /// The record of the innermost call frame, or the root record.
    CallFrame* m_innermost = m_call_frames.data();

    /// The transaction context of the outermost execution, which the nested ones share,
    /// empty until the first use.
    std::optional<evmc_tx_context> m_tx_context;

    /// Returns the beginning and the size of the segment following the one of the innermost
    /// call frame, large enough for the call frame of an execution with @p gas, allocated if
    /// needed.
    EVMONE_EXPORT std::pair<uint8_t*, size_t> use_next_segment(int64_t gas) noexcept;

public:
    /// The output of the last precompile call, which the host keeps until its next call.
    bytes precompile_output;

    EVMONE_EXPORT VMContext() noexcept;

    VMContext(const VMContext&) = delete;
    VMContext& operator=(const VMContext&) = delete;

    /// Enters the call frame of the execution of the message, nested in the call frames entered
    /// before, and lends its stack space and memory reservation until leave_call_frame(). Entering
    /// the outermost call frame drops the cached transaction context.
    /// Requires msg.depth ≤ MAX_CALL_DEPTH, and the innermost execution suspended in a call.
    CallFrameSpace enter_call_frame(const evmc_message& msg) noexcept
    {
        abort_unless(static_cast<size_t>(msg.depth) <= MAX_CALL_DEPTH, "call depth above 1024");
        auto* const caller = m_innermost;
        abort_unless(caller != &m_call_frames.back(), "too many nested executions");
        if (caller == m_call_frames.data())  // The outermost call frame.
            m_tx_context.reset();

        assert(caller->memory_end != nullptr);
        auto* begin = caller->memory_end;
        auto available = static_cast<size_t>(caller->reservation_end - begin);
        if (!call_frame_fits(available, msg.gas)) [[unlikely]]
            std::tie(begin, available) = use_next_segment(msg.gas);

        m_innermost = caller + 1;
        *m_innermost = {.reservation_end = begin + available};
        // The stack items are not initialized: a stack slot is written before it is read.
        return {reinterpret_cast<uint256*>(begin), begin + STACK_SPACE_SIZE,
            available - STACK_SPACE_SIZE, &m_tx_context, &m_innermost->memory_end};
    }

    /// Leaves the innermost call frame. Its memory, with the output of the execution, stays valid
    /// until a call frame is entered.
    void leave_call_frame() noexcept
    {
        assert(m_innermost != m_call_frames.data());
        --m_innermost;
    }
};
}  // namespace evmone
