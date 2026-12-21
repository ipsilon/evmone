// evmone: Fast Ethereum Virtual Machine implementation
// Copyright 2026 The evmone Authors.
// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "constants.hpp"
#include "execution_state.hpp"

namespace evmone
{
/// The VM context: the resources reused by executions, the EVM stack spaces and memories of
/// the call frames, which it lends to the execution states.
class VMContext
{
    /// The EVM stack space and memory allocation of a call frame.
    struct CallFrameBuffers
    {
        /// The storage of an EVM stack space.
        struct StackStorage
        {
            /// Stack space items are aligned to 256 bits for better packing in cache lines.
            alignas(sizeof(uint256)) uint256 items[STACK_LIMIT];
        };

        struct FreeDeleter
        {
            void operator()(uint8_t* p) const noexcept { std::free(p); }
        };

        std::unique_ptr<StackStorage> stack_space = std::make_unique<StackStorage>();

        /// The memory allocation, null while lent to an execution state.
        // Allocated up front: allocated at the first growth, after the allocations of the
        // execution, it makes the later malloc() calls slower.
        std::unique_ptr<uint8_t[], FreeDeleter> memory_data{
            Memory::reallocate(nullptr, Memory::page_size)};

        size_t memory_capacity = Memory::page_size;
    };

    /// The buffers of the call frames, in the nesting order of the executions.
    std::vector<CallFrameBuffers> m_call_frame_buffers;

    /// The buffers of the next call frame, after the ones lent.
    CallFrameBuffers* m_next_buffers = m_call_frame_buffers.data();

    /// The transaction context of the outermost execution, which the nested ones share,
    /// fetched from the host at the first use.
    std::optional<evmc_tx_context> m_tx_context;

    /// Creates the buffers of the next call frame.
    CallFrameBuffers* create_call_frame_buffers() noexcept;

public:
    /// The output of the last precompile call, which the host keeps until its next call.
    bytes precompile_output;

    VMContext() = default;

    VMContext(const VMContext&) = delete;
    VMContext& operator=(const VMContext&) = delete;

    /// Enters the call frame of the execution of the message, nested in the call frames entered
    /// before, and lends its stack space and memory until leave_call_frame(). Entering the
    /// outermost call frame drops the cached transaction context.
    /// Requires msg.depth ≤ MAX_CALL_DEPTH.
    CallFrameSpace enter_call_frame(const evmc_message& msg) noexcept
    {
        abort_unless(static_cast<size_t>(msg.depth) <= MAX_CALL_DEPTH, "call depth above 1024");
        auto* buffers = m_next_buffers;
        if (buffers == m_call_frame_buffers.data())  // The outermost call frame.
            m_tx_context.reset();
        if (buffers == std::to_address(m_call_frame_buffers.end())) [[unlikely]]
            buffers = create_call_frame_buffers();
        m_next_buffers = buffers + 1;
        assert(buffers->memory_data != nullptr);
        return {buffers->stack_space->items, buffers->memory_data.release(),
            buffers->memory_capacity, &m_tx_context};
    }

    /// Leaves the innermost call frame and takes back its memory, which the growth may have
    /// reallocated. The memory, with the output of the execution, stays valid until a call frame
    /// is entered.
    void leave_call_frame(Memory& memory) noexcept
    {
        auto& buffers = *--m_next_buffers;
        INTX_REQUIRE(buffers.memory_data == nullptr);
        buffers.memory_data.reset(memory.data());
        buffers.memory_capacity = memory.capacity();
    }
};
}  // namespace evmone
