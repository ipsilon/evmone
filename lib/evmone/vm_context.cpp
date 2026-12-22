// evmone: Fast Ethereum Virtual Machine implementation
// Copyright 2026 The evmone Authors.
// SPDX-License-Identifier: Apache-2.0

#include "vm_context.hpp"
#include <evmone/evmone.hpp>

namespace evmone
{
VMContext::VMContext() noexcept
{
    auto* const segment = add_segment();
    m_call_frames[0] = {segment, segment + SEGMENT_SIZE};
}

uint8_t* VMContext::add_segment() noexcept
{
    auto* const segment = static_cast<uint8_t*>(
        ::operator new[](SEGMENT_SIZE, std::align_val_t{CALL_FRAME_ALIGNMENT}, std::nothrow));
    abort_unless(segment != nullptr, "out of memory");
    return m_segments.emplace_back(segment).get();
}

uint8_t* VMContext::use_next_segment() noexcept
{
    size_t i = 0;
    while (m_segments[i].get() + SEGMENT_SIZE != m_innermost->segment_end)
    {
        ++i;
        assert(i < m_segments.size());
    }

    ++i;
    return i < m_segments.size() ? m_segments[i].get() : add_segment();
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
