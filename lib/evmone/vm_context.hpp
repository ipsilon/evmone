// evmone: Fast Ethereum Virtual Machine implementation
// Copyright 2026 The evmone Authors.
// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "constants.hpp"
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
        m_execution_states.reserve(MAX_CALL_DEPTH + 1);
    }

    VMContext(const VMContext&) = delete;
    VMContext& operator=(const VMContext&) = delete;

    /// Returns the execution state of the call depth, creating it if needed.
    /// Requires depth ≤ MAX_CALL_DEPTH.
    [[nodiscard]] ExecutionState& get_execution_state(size_t depth) noexcept;
};
}  // namespace evmone
