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

/// The least size of a call frame: of its stack space, and its EVM memory and return data together.
/// An execution with up to 2^28 gas can't pay for more.
// TODO: Consider 8 MiB, i.e. segments of 16 MiB. The execution-specs tests pass with it, but the
// safe gas limit lowers to 2^26 (about 67M).
constexpr size_t MIN_CALL_FRAME_SIZE = size_t{16} << 20;

/// The size of a segment: two call frames of MIN_CALL_FRAME_SIZE.
constexpr size_t SEGMENT_SIZE = 2 * MIN_CALL_FRAME_SIZE;

/// The VM context: the resources reused by executions, the segments of memory for the EVM stacks
/// and memories of their call frames, which it lends to the execution states.
///
/// A call frame holds the EVM stack space and then the reservation of the EVM memory: the rest of
/// the segment. A nested call frame starts where the memory of the call frame it is nested in
/// ends, which doesn't change before the nested execution ends. If less than MIN_CALL_FRAME_SIZE
/// is left there, it starts the next segment. The segments are allocated as needed and kept until
/// the context is destroyed.
///
/// This gives the following properties:
/// - The EVM memory never moves.
/// - The return data stays in the segment of the callee. It moves, to the end of the segment, only
///   when the memory of the caller grows over it.
/// - The call frames take at least half of a segment before the next one is used, whatever gas
///   they have: a call frame up to MIN_CALL_FRAME_SIZE at the beginning of a segment leaves room
///   for a nested one.
class VMContext
{
    /// A segment of memory for the call frames.
    struct Segment
    {
        alignas(CALL_FRAME_ALIGNMENT) uint8_t data[SEGMENT_SIZE];
    };

    /// The segments, uninitialized, used in the nesting order of the call frames.
    std::vector<std::unique_ptr<Segment>> m_segments;

    /// The root memory, of no execution: empty, with the first segment as the reservation.
    const Memory m_root_memory;

    /// The root memory and then the memories of the call frames in the nesting order of the
    /// executions, whose states register them.
    std::array<const Memory*, MAX_CALL_DEPTH + 2> m_memories{&m_root_memory};

    /// The number of the call frames entered.
    size_t m_num_call_frames = 0;

    /// The transaction context of the outermost execution, which the nested ones share,
    /// empty until the first use.
    std::optional<evmc_tx_context> m_tx_context;

    /// Allocates a segment and returns its beginning.
    uint8_t* add_segment() noexcept;

    /// Returns the beginning of the segment following the one of the innermost call frame,
    /// allocated if needed.
    EVMONE_EXPORT uint8_t* use_next_segment() noexcept;

public:
    /// The output of the last precompile call, which the host keeps until its next call.
    bytes precompile_output;

    EVMONE_EXPORT VMContext() noexcept;

    VMContext(const VMContext&) = delete;
    VMContext& operator=(const VMContext&) = delete;

    /// Enters the call frame of the execution of the message, nested in the call frames entered
    /// before, and lends its stack space and memory reservation until leave_call_frame(). Entering
    /// the outermost call frame drops the cached transaction context.
    /// Requires msg.depth ≤ MAX_CALL_DEPTH, and the innermost execution waiting for a call.
    CallFrameSpace enter_call_frame(const evmc_message& msg) noexcept
    {
        abort_unless(static_cast<size_t>(msg.depth) <= MAX_CALL_DEPTH, "call depth above 1024");
        abort_unless(m_num_call_frames <= MAX_CALL_DEPTH, "too many nested executions");
        if (m_num_call_frames == 0)  // The outermost call frame.
            m_tx_context.reset();

        const auto& caller_memory = *m_memories[m_num_call_frames];
        // The call frame may overwrite the return data of the caller: the call has cleared it.
        assert(caller_memory.return_data().empty());
        auto* begin = caller_memory.end();
        auto size = caller_memory.rest_size();
        if (size < MIN_CALL_FRAME_SIZE) [[unlikely]]
        {
            begin = use_next_segment();
            size = SEGMENT_SIZE;
        }

        ++m_num_call_frames;
        // The stack items are not initialized: a stack slot is written before it is read.
        return {reinterpret_cast<uint256*>(begin), begin + STACK_SPACE_SIZE,
            size - STACK_SPACE_SIZE, &m_tx_context, &m_memories[m_num_call_frames]};
    }

    /// Leaves the innermost call frame. Its memory, with the output of the execution, stays valid
    /// until a call frame is entered or the memory of the caller grows.
    void leave_call_frame() noexcept
    {
        assert(m_num_call_frames != 0);
        --m_num_call_frames;
    }
};
}  // namespace evmone
