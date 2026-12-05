// evmone: Fast Ethereum Virtual Machine implementation
// Copyright 2026 The evmone Authors.
// SPDX-License-Identifier: Apache-2.0

#include "vm_context.hpp"
#include <evmone/evmone.hpp>

namespace evmone
{
VMContext::VMContext() noexcept
{
    // The capacity for the root call frame and all possible depths.
    m_call_frames.reserve(MAX_CALL_DEPTH + 2);
    auto& root = m_call_frames.emplace_back();
    m_segments.emplace_back(SEGMENT_SIZE);
    root.state.memory = Memory{m_segments[0].data(), SEGMENT_SIZE};
    m_top = &root;
    m_depth_0_call_frame = &root + 1;
}

void VMContext::create_call_frames(size_t depth) noexcept
{
    // Out of line: GCC inlines the resize into execute(), which slows down the lookup.
    // TODO: Create one call frame at a time once the API forbids arbitrary depths (used in tests).
    m_call_frames.resize(depth + 2);
}

std::pair<uint8_t*, size_t> VMContext::use_next_segment(int64_t gas) noexcept
{
    // The caller's segment, where its memory reservation ends: every reservation ends at the end
    // of its segment.
    auto& caller_memory = m_top->state.memory;
    const auto* const reservation_end =
        caller_memory.end() + (caller_memory.capacity() - caller_memory.size());
    size_t segment = 0;
    while (m_segments[segment].data() + m_segments[segment].size() != reservation_end)
    {
        ++segment;
        assert(segment < m_segments.size());
    }

    // The segments after the caller's are free: use the next one if it is large enough for two
    // such call frames.
    ++segment;
    [[maybe_unused]] const auto is_free = [this](const Segment& next) noexcept {
        for (auto* call_frame = m_top; call_frame != nullptr; call_frame = call_frame->caller)
        {
            auto& memory = call_frame->state.memory;
            if (memory.end() + (memory.capacity() - memory.size()) == next.data() + next.size())
                return false;
        }
        return true;
    };
    assert(segment == m_segments.size() || is_free(m_segments[segment]));
    const auto size = call_frame_fits(SEGMENT_SIZE / 2, gas) ? SEGMENT_SIZE : LARGE_SEGMENT_SIZE;
    if (segment == m_segments.size())
        m_segments.emplace_back(size);
    else if (m_segments[segment].size() < size)
        m_segments[segment] = Segment{size};
    return {m_segments[segment].data(), m_segments[segment].size()};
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
