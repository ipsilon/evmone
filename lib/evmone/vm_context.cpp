// evmone: Fast Ethereum Virtual Machine implementation
// Copyright 2026 The evmone Authors.
// SPDX-License-Identifier: Apache-2.0

#include "vm_context.hpp"
#include <evmone/evmone.hpp>

namespace evmone
{
VMContext::VMContext() noexcept
{
    // The capacity for all possible depths.
    m_frames.reserve(1025);
    m_segments.emplace_back(SEGMENT_SIZE);
}

ExecutionState& VMContext::enter(const evmc_message& msg, evmc_revision rev,
    const evmc_host_interface& host, evmc_host_context* ctx, bytes_view code) noexcept
{
    const auto depth = static_cast<size_t>(msg.depth);
    // Capacity is sufficient for all possible depths, so no reallocation happens.
    abort_unless(depth < m_frames.capacity(), "call depth above 1024");
    auto* const frame = m_frames.data() + depth;
    if (frame >= std::to_address(m_frames.end()))  // Optimization: check with pointers.
        m_frames.resize(depth + 1);

    auto segment = m_top != nullptr ? m_top->segment : 0;
    auto* begin = m_top != nullptr ? m_top->state.memory.end() : m_segments[0].data();
    auto available =
        static_cast<size_t>(m_segments[segment].data() + m_segments[segment].size() - begin);
    if (!frame_fits(available, msg.gas)) [[unlikely]]
    {
        // The segments after the top frame's are free: use the next one if it is large enough.
        ++segment;
        const auto size = frame_fits(SEGMENT_SIZE, msg.gas) ? SEGMENT_SIZE : LARGE_SEGMENT_SIZE;
        if (segment == m_segments.size())
            m_segments.emplace_back(size);
        else if (m_segments[segment].size() < size)
            m_segments[segment] = Segment{size};
        begin = m_segments[segment].data();
        available = m_segments[segment].size();
    }
    assert(frame_fits(available, msg.gas));

    frame->caller = m_top;
    frame->segment = segment;
    m_top = frame;

    auto& state = frame->state;
    state.reset(msg, rev, host, ctx, code);
    asan_unpoison(begin, StackSpace::SIZE);
    // The stack items are not initialized: a stack slot is written before it is read.
    state.stack_space = StackSpace{reinterpret_cast<uint256*>(begin)};
    state.memory = Memory{begin + StackSpace::SIZE, available - StackSpace::SIZE};
    return state;
}

void VMContext::leave() noexcept
{
    assert(m_top != nullptr);
    auto& state = m_top->state;
    asan_poison(state.stack_space.bottom(), StackSpace::SIZE + state.memory.size());
    m_top = m_top->caller;
}

VMContextPtr create_vm_context() noexcept
{
    return VMContextPtr{new VMContext};
}

void VMContextDeleter::operator()(VMContext* vm_ctx) const noexcept
{
    delete vm_ctx;
}
}  // namespace evmone
