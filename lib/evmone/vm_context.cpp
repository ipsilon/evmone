// evmone: Fast Ethereum Virtual Machine implementation
// Copyright 2026 The evmone Authors.
// SPDX-License-Identifier: Apache-2.0

#include "vm_context.hpp"
#include <evmone/evmone.hpp>

namespace evmone
{
VMContext::CallFrameBuffers* VMContext::create_call_frame_buffers() noexcept
{
    // Out of line, to keep the emplace_back() out of execute().
    return &m_call_frame_buffers.emplace_back();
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
