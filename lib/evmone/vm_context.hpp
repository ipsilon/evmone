// evmone: Fast Ethereum Virtual Machine implementation
// Copyright 2026 The evmone Authors.
// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "constants.hpp"
#include "execution_state.hpp"

namespace evmone
{
/// The VM context: the resources reused by executions, the EVM stack spaces and memories of all
/// call depths, which it lends to the execution states.
class VMContext
{
    friend class ExecutionState;

    /// The EVM stack space and memory allocation of a call depth.
    struct DepthBuffers
    {
        /// The storage of an EVM stack space.
        struct StackStorage
        {
            /// Stack space items are aligned to 256 bits for better packing in cache lines.
            alignas(sizeof(uint256)) uint256 items[StackSpace::limit];
        };

        struct FreeDeleter
        {
            void operator()(uint8_t* p) const noexcept { std::free(p); }
        };

        /// The memory capacity allocated with the buffers.
        static constexpr size_t INITIAL_MEMORY_CAPACITY = 4 * 1024;

        static uint8_t* allocate_memory(size_t capacity) noexcept
        {
            auto* const data = static_cast<uint8_t*>(std::malloc(capacity));
            abort_unless(data != nullptr, "out of memory");
            return data;
        }

        std::unique_ptr<StackStorage> stack_space = std::make_unique<StackStorage>();

        /// The memory allocation, null while lent to an execution state.
        // Allocated up front: allocated at the first growth, after the allocations of the
        // execution, it makes the later malloc() calls slower.
        std::unique_ptr<uint8_t[], FreeDeleter> memory_data{
            allocate_memory(INITIAL_MEMORY_CAPACITY)};

        size_t memory_capacity = INITIAL_MEMORY_CAPACITY;
    };

    std::vector<DepthBuffers> m_depth_buffers;

    /// Creates the missing buffers up to the call depth.
    void create_depth_buffers(size_t depth) noexcept;

    /// Lends the stack space and memory of the call depth of the state's message to the state,
    /// creating them if needed.
    void acquire(ExecutionState& state) noexcept
    {
        const auto depth = static_cast<size_t>(state.msg->depth);
        abort_unless(depth <= MAX_CALL_DEPTH, "call depth above 1024");
        // Capacity is sufficient for all possible depths, so no reallocation happens.
        assert(m_depth_buffers.capacity() >= MAX_CALL_DEPTH + 1);
        auto* const buffers = m_depth_buffers.data() + depth;
        // Optimization: check with pointers.
        // TODO: Create the buffers of one depth at a time, with emplace_back(), once the API
        // forbids arbitrary depths (used in tests).
        if (buffers >= std::to_address(m_depth_buffers.end()))
            create_depth_buffers(depth);

        state.stack_space = StackSpace{buffers->stack_space->items};
        state.memory =
            Memory{buffers->memory_data.release(), std::exchange(buffers->memory_capacity, 0)};
    }

    /// Takes back the memory, which the growth may have reallocated.
    void release(ExecutionState& state) noexcept
    {
        auto& buffers = m_depth_buffers[static_cast<size_t>(state.msg->depth)];
        INTX_REQUIRE(buffers.memory_data == nullptr);
        buffers.memory_data.reset(state.memory.data());
        buffers.memory_capacity = state.memory.capacity();
    }

public:
    /// The output of the last precompile call, which the host keeps until its next call.
    bytes precompile_output;

    VMContext()
    {
        // The capacity for all possible depths.
        m_depth_buffers.reserve(MAX_CALL_DEPTH + 1);
    }

    VMContext(const VMContext&) = delete;
    VMContext& operator=(const VMContext&) = delete;
};

inline ExecutionState::ExecutionState(VMContext& vm_ctx, const evmc_message& message,
    Revision revision, const evmc_host_interface& host_interface, evmc_host_context* host_ctx,
    bytes_view _code) noexcept
  : code{_code},
    msg{&message},
    host{host_interface, host_ctx},
    rev{revision},
    state_gas{{.left = message.state_gas}},
    m_vm_ctx{vm_ctx}
{
    vm_ctx.acquire(*this);
}

inline ExecutionState::~ExecutionState() noexcept
{
    m_vm_ctx.release(*this);
}
}  // namespace evmone
