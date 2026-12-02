// evmone: Fast Ethereum Virtual Machine implementation
// Copyright 2026 The evmone Authors.
// SPDX-License-Identifier: Apache-2.0

#include "vm_context.hpp"
#include <evmone/evmone.hpp>

namespace evmone
{
ExecutionState& VMContext::enter(const evmc_message& msg, evmc_revision rev,
    const evmc_host_interface& host, evmc_host_context* ctx, bytes_view code) noexcept
{
    const auto depth = static_cast<size_t>(msg.depth);
    // Capacity is sufficient for all possible depths, so no reallocation happens.
    abort_unless(depth < m_execution_states.capacity(), "call depth above 1024");
    auto* const state = m_execution_states.data() + depth;
    if (state >= std::to_address(m_execution_states.end()))  // Optimization: check with pointers.
        m_execution_states.resize(depth + 1);
    state->reset(msg, rev, host, ctx, code);
    return *state;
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
