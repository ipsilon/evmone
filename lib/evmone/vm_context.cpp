// evmone: Fast Ethereum Virtual Machine implementation
// Copyright 2026 The evmone Authors.
// SPDX-License-Identifier: Apache-2.0

#include "vm_context.hpp"
#include <evmone/evmone.hpp>

namespace evmone
{
void VMContext::create_execution_states(size_t depth) noexcept
{
    // Out of line: GCC inlines the resize into execute(), which slows down the lookup.
    // TODO: Create one state at a time once the API forbids arbitrary depths (used in tests).
    m_execution_states.resize(depth + 1);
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
