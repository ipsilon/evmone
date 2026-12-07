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

    /// Creates the missing execution states up to the call depth.
    void create_execution_states(size_t depth) noexcept;

public:
    /// The output of the last precompile call, which the host keeps until its next call.
    bytes precompile_output;

    VMContext()
    {
        // The capacity for all possible depths.
        m_execution_states.reserve(MAX_CALL_DEPTH + 1);
    }

    VMContext(const VMContext&) = delete;
    VMContext& operator=(const VMContext&) = delete;

    /// Returns the execution state of the call depth, creating it if needed.
    /// Requires depth ≤ MAX_CALL_DEPTH.
    [[nodiscard]] ExecutionState& get_execution_state(size_t depth) noexcept
    {
        abort_unless(depth <= MAX_CALL_DEPTH, "call depth above 1024");
        // Capacity is sufficient for all possible depths, so no reallocation happens.
        assert(m_execution_states.capacity() >= MAX_CALL_DEPTH + 1);
        auto* const state = m_execution_states.data() + depth;
        // Optimization: check with pointers.
        if (state >= std::to_address(m_execution_states.end()))
            create_execution_states(depth);
        return *state;
    }
};
}  // namespace evmone
