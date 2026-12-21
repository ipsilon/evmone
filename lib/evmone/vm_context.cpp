// evmone: Fast Ethereum Virtual Machine implementation
// Copyright 2026 The evmone Authors.
// SPDX-License-Identifier: Apache-2.0

#include "vm_context.hpp"
#include <evmone/evmone.hpp>

namespace evmone
{
VMContext::VMContext() noexcept
{
    const auto& segment = m_segments.emplace_back(SEGMENT_SIZE);
    m_call_frames[0] = {segment.data(), segment.data() + segment.size()};
}

std::pair<uint8_t*, size_t> VMContext::use_next_segment(int64_t gas) noexcept
{
    // The segment of the innermost call frame, where its memory reservation ends: every reservation
    // ends at the end of its segment.
    const auto* const reservation_end = m_innermost->reservation_end;
    size_t segment = 0;
    while (m_segments[segment].data() + m_segments[segment].size() != reservation_end)
    {
        ++segment;
        assert(segment < m_segments.size());
    }

    // The segments after it are free: use the next one if it is large enough for two such call
    // frames.
    ++segment;
    [[maybe_unused]] const auto is_free = [this](const Segment& next) noexcept {
        for (const auto* frame = m_call_frames.data(); frame <= m_innermost; ++frame)
        {
            if (frame->reservation_end == next.data() + next.size())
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
