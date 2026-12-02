// evmone: Fast Ethereum Virtual Machine implementation
// Copyright 2026 The evmone Authors.
// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "execution_state.hpp"

namespace evmone
{
/// The VM context: the resources reused by executions, the execution states of all call depths.
class VMContext
{
    std::vector<ExecutionState> m_execution_states;

public:
    VMContext()
    {
        // The capacity for all possible depths.
        m_execution_states.reserve(1025);
    }

    VMContext(const VMContext&) = delete;
    VMContext& operator=(const VMContext&) = delete;

    /// Returns the execution state of the message depth, reset for the execution of the message.
    /// Requires msg.depth ≤ 1024.
    [[nodiscard]] ExecutionState& enter(const evmc_message& msg, evmc_revision rev,
        const evmc_host_interface& host, evmc_host_context* ctx, bytes_view code) noexcept;
};
}  // namespace evmone
