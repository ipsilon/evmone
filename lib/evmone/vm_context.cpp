// evmone: Fast Ethereum Virtual Machine implementation
// Copyright 2026 The evmone Authors.
// SPDX-License-Identifier: Apache-2.0

#include "vm_context.hpp"
#include <evmone/evmone.hpp>

namespace evmone
{
VMContext::VMContext() noexcept : m_root_memory{add_segment(), SEGMENT_SIZE} {}

uint8_t* VMContext::add_segment() noexcept
{
    auto* const segment = new (std::nothrow) Segment;  // Not Segment{}, which zeroes the data.
    abort_unless(segment != nullptr, "out of memory");
    return m_segments.emplace_back(segment)->data;
}

uint8_t* VMContext::use_next_segment() noexcept
{
    const auto& memory = *m_memories[m_num_call_frames];
    const auto* const segment_end = memory.end() + memory.rest_size();
    size_t i = 0;
    while (m_segments[i]->data + SEGMENT_SIZE != segment_end)
    {
        ++i;
        assert(i < m_segments.size());
    }

    ++i;
    return i < m_segments.size() ? m_segments[i]->data : add_segment();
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
